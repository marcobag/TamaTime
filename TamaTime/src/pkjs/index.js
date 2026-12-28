'use strict';

var agenda = require('./agenda');
var Clay = require('@rebble/clay');
var configuration = require('./config');
var messageKeys = require('message_keys');
var SETTINGS = 'TAMATIME_LINK';
var CACHE = 'beeplet.readings.v5';
var CONTEXT = 'beeplet.context.v5';
var options = loadOptions();
// Clay registers component types at construction. The watch model may only
// be known at showConfiguration, when unsupported controls are omitted.
var clay = new Clay(configuration(options, true), validateForm, { autoHandleEvents: false });
var activeRequest = null;
var lastRequest = 0;
// Session-only evidence. Never persist URLs, error strings or response data
// here. Each timestamp confirms one hop, even if a later hop fails.
function emptySync() {
  return {watchAt:0,serverAt:0,deliveredAt:0,state:'idle',code:0};
}
var sync = emptySync();
function syncStatus() {
  var snapshot = Object.assign({},sync);
  var age = Date.now()-lastRequest;
  if (snapshot.state==='fetching' && (age>5000 || age<0)) snapshot.state='timeout';
  if (snapshot.state==='queued' && (age>15000 || age<0)) snapshot.state='delivery';
  return snapshot;
}
var sending = null;
var pendingImage = null;
var lastReplay = 0;
var pendingOptions = false;
var pendingSky = false;
var clearAgenda = false;
var clearPrevious = false;
var revision = 0;
var lastLCD = null;
// Preview data is local, ephemeral and independent of server-side telemetry.
var previewPower = null, previewPet = null;
var skySource = null, sky = null, skyVersion = 0;

function platform() {
  try { return Pebble.getActiveWatchInfo().platform; } catch (e) { return ''; }
}

function modernDial(model) {
  return model === 'emery' || model === 'gabbro';
}

function agendaEnabled() {
  return !!(options.APIServerUrl && options.Agenda && options.Style && modernDial(platform()));
}

function degrees(prop) {
  var n=prop && prop.numericValue;
  if (!n || !Number.isFinite(n.value) || (n.unit!=='°C' && n.unit!=='°F')) return null;
  var value=Math.round(n.value);
  return value>=-99 && value<=(n.unit==='°C'?70:155) ? value : null;
}

function dialSettings(input, modern) {
  var result = {};
  configuration.dialFields(modern).forEach(function (field) {
    var value = input[field.key];
    if (field.choices) {
      result[field.key] = typeof value === 'number' && value >= 0 &&
        value < field.choices.length && Math.floor(value) === value ? value : 0;
    } else result[field.key] = typeof value === 'boolean' ? value : field.initial;
  });
  return result;
}

// Each toggle stores its difference from the default, so old installations
// and explicit resets both produce an all-zero word. Inputs are sanitized.
function dialWord(settings) {
  var word = 0;
  configuration.dialFields(modernDial(platform())).forEach(function (field) {
    var value = settings[field.key];
    word |= (field.choices ? value : +(value !== field.initial)) << field.bit;
  });
  return word >>> 0;
}

// Pebble's standard codes stop at 8. Some providers also supply a more
// specific condition. Only match explicit current conditions, never a
// forecast, a humidity threshold, or heavy rain alone.
function conditionCode(p) {
  function label(shape) {
    var s = shape && shape.text;
    return typeof s === 'string' && s.length <= 96 ?
      s.toLowerCase().trim().replace(/[\s_-]+/g,' ') : '';
  }
  var code = p.condition_code || {}, condition = p.condition || {};
  var names = [label(code.shortText), label(code.longText),
               label(condition.longText), label(condition.shortText)];
  var codes = ['unknown','sun','partly cloudy','cloudy','light rain','heavy rain',
               'light snow','heavy snow','rain and snow'];
  var basic = 0;
  for (var i = 0; i < names.length; ++i) {
    var s = names[i];
    if (!s) continue;
    if (/^(?:(?:light|heavy|severe|scattered|isolated|local) )?(?:thunderstorms?|thunder storms?|t ?storms?|thunder)(?: (?:and|with) (?:light |heavy )?(?:rain|showers|hail))?$/.test(s) ||
        /^(?:light |heavy )?(?:rain|showers) (?:and|with) (?:thunderstorms?|thunder|lightning)$/.test(s) ||
        /^(?:(?:pioggia|rovesci) (?:e|con) )?temporal[ei](?: (?:fort[ei]|spars[io]|isolat[io]|local[ei]|con (?:pioggia|grandine|fulmini)))?$/.test(s) ||
        /^(?:rovesci temporaleschi|pioggia temporalesca)$/.test(s)) return 9;
    if (/^(?:(?:dense|freezing|thick|light|patchy) )?(?:fog|foggy)$/.test(s) ||
        /^(?:nebbia(?: (?:fitta|densa|gelata|a banchi))?|banchi di nebbia|nebbios[oa])$/.test(s)) return 10;
    if (!basic && i < 2) basic = Math.max(0, codes.indexOf(s));
  }
  return basic;
}

// Only an explicit speed can move the trees. An absent unit, rain or a
// manual storm scene cannot establish that the wind is blowing.
function windLevel(prop) {
  var sample = prop && prop.numericValue;
  if (!sample || !Number.isFinite(sample.value) || sample.value <= 0) return 0;
  var kmh = sample.value;
  switch (sample.unit) {
    case 'km/h': break;
    case 'm/s': kmh *= 3.6; break;
    case 'mph': kmh *= 1.609344; break;
    case 'knots': kmh *= 1.852; break;
    default: return 0;
  }
  if (!Number.isFinite(kmh)) return 0;
  return kmh >= 20 ? 2 : kmh >= 6 ? 1 : 0;
}

// Pebble reports the direction the wind comes from. Codes 0–2 retain
// the speed-only format. Codes 3–18 pair two speeds per sector, N to NW.
function windCode(p) {
  var level = windLevel(p.wind_speed);
  var bearing = p.wind_direction && p.wind_direction.numericValue;
  if (!level || !bearing || !Number.isFinite(bearing.value) ||
      bearing.value < 0 || bearing.value > 360) return level;
  var unit = bearing.unit;
  if (unit != null && (typeof unit !== 'string' || !/^(?:°|deg|degrees?)?$/i.test(unit.trim()))) return level;
  var sector = Math.round(bearing.value / 45) % 8;
  return 3 + 2 * sector + (level - 1);
}

// Weather stays on the phone and watch. Reuse the first Pebble weather
// location. No GPS polling, web keys, independent timers or radio updates.
function subscribeSky() {
  var enabled = options.Style === 2 && options.Weather && options.APIServerUrl &&
    modernDial(platform()) && typeof Pebble.subscribeToSource === 'function';
  if (!enabled) {
    ++skyVersion;
    if (skySource) { try { skySource.unsubscribe(); } catch (e) {} }
    skySource = sky = null;
    return;
  }
  if (skySource) return;
  var version = ++skyVersion;
  try {
    skySource = Pebble.subscribeToSource({
      category: 'weather', item: 'location', limit: 1,
      properties: ['condition_code','condition','sunrise','sunset','wind_speed','wind_direction','temperature'],
      onData: function (event) {
        if (version !== skyVersion) return;
        sky = null;
        var source = event && event.instances && event.instances[0];
        if (!source || !source.properties) return;
        var p = source.properties;
        function minute(prop) {
          var sec = prop && prop.timestamp && prop.timestamp.value;
          if (!Number.isFinite(sec) || Math.abs(Date.now()/1000 - sec) > 86400) return 65535;
          var d = new Date(sec * 1000);
          return 60*d.getHours() + d.getMinutes();
        }
        var rise = minute(p.sunrise), set = minute(p.sunset);
        var now = Date.now(), expires = now + 2 * 3600000;
        if (Number.isFinite(event.validUntilMs) && event.validUntilMs > 0) expires = Math.min(expires, event.validUntilMs);
        sky = { at: now, until: expires, code: conditionCode(p), rise: rise, set: set,
                wind: windCode(p), degrees: degrees(p.temperature) };
      },
      onError: function () { if (version === skyVersion) sky = null; }
    });
  } catch (e) { skySource = sky = null; }
}

function currentSky() {
  var now = Date.now();
  return sky && now >= sky.at && now < sky.until ? sky : {code:0, rise:65535, set:65535, wind:0};
}

function moonPhase() {
  // Eight approximate phases from the January 2000 reference new moon.
  var cycles = (Date.now() - 947182440000) / 2551442844;
  return Math.round((cycles - Math.floor(cycles)) * 8) % 8;
}

function weatherBytes() {
  var data = currentSky();
  // Bits 0–2 are the moon phase, bits 3–7 carry wind in the same six bytes.
  var payload = [options.Scene || data.code, data.rise & 255, data.rise >> 8, data.set & 255, data.set >> 8,
          moonPhase() | (data.wind << 3)];
  if (options.Temperature && Number.isInteger(data.degrees)) payload.push(100+data.degrees);
  return payload;
}

// Standalone Clay callback. Re-enter the private ID when the destination changes.
// The previous ID is never embedded in the configuration page.
function validateForm() {
  var page = this;
  page.on(page.EVENTS.AFTER_BUILD, function () {
    var url = page.getItemByMessageKey('APIServerUrl').$manipulatorTarget[0];
    var id = page.getItemByMessageKey('PebbleID').$manipulatorTarget[0];
    var previous = url.value;
    function validate() {
      var target = url.value.trim().replace(/\/+$/, '');
      var hasSavedId = previous && previous === target;
      id.setCustomValidity(target && !hasSavedId && !id.value.trim()
        ? 'Incolla x-pebble-id dalle impostazioni di TE4P.' : '');
    }
    url.addEventListener('input', validate);
    id.addEventListener('input', validate);
    validate();
  });
}

function endpoint(input) {
  if (typeof input !== 'string' || input.length > 512) return '';
  var url = input.trim().replace(/\/+$/, '');
  var m = /^(https?):\/\/([a-z0-9._-]+|\[[a-f0-9:.]+\])(?::(\d{1,5}))?((?:\/[a-z0-9_~-]+)*\/watchface)$/i.exec(url);
  if (!m || +m[3] > 65535 || +m[3] === 0 || !/\/watchface$/.test(url) || /\/pebble\//i.test(url)) return '';
  if (m[1].toLowerCase() === 'http') {
    // Limit plain HTTP to explicit, private addresses and local mDNS names.
    var host = m[2].toLowerCase();
    var lan = /^(?:10\.\d{1,3}|192\.168|172\.(?:1[6-9]|2\d|3[01]))\.\d{1,3}\.\d{1,3}$/.test(host)
      && host.split('.').every(function (n) { return +n <= 255 && String(+n) === n; });
    if (!lan && !/\.local$/.test(host)) return '';
  }
  return url;
}

function validKey(value) {
  return typeof value === 'string' && /^[\x21-\x7e]{1,512}$/.test(value);
}

function clean(input) {
  var url = typeof input.APIServerUrl === 'string' ? input.APIServerUrl.trim().replace(/\/+$/, '') : '';
  var id = typeof input.PebbleID === 'string' ? input.PebbleID.trim() : '';
  // Never query /pebble/state or /state: they can transfer control of the game.
  if (!endpoint(url) || !validKey(id)) {
    url = '';
    id = '';
  }
  var mode = Number(input.MotionMode);
  // Keep the entire profile on the phone when switching watch models.
  return Object.assign(dialSettings(input, true), {
    APIServerUrl: url, PebbleID: id, MotionMode: mode === 1 || mode === 2 || mode === 3 || mode === 4 ? mode : 0,
    UseSeconds: input.UseSeconds === true, SwapScreens: input.SwapScreens === true,
    Style: input.Style === 2 ? 2 : input.Style === 0 || (input.Style === undefined && input.Studio === false) ? 0 : 1,
    Agenda: input.Agenda === true, HideTitles: input.HideTitles === true,
    Temperature: input.Temperature !== false,
    SecondLook: input.SecondLook !== false, Weather: input.Weather === true,
    Scene: Number.isInteger(input.Scene) && input.Scene >= 0 && input.Scene <= 10 ? input.Scene : 0,
    ConnectionEpoch: Number.isSafeInteger(input.ConnectionEpoch) && input.ConnectionEpoch>0 ? input.ConnectionEpoch : 0,
    Dashboard: input.Dashboard === true,
    PowerHistory: input.PowerHistory === undefined || input.PowerHistory === true
  });
}

function loadOptions() {
  try {
    var saved = JSON.parse(localStorage.getItem(SETTINGS)) || {};
    var profile = clean(saved);
    // A pre-5.6 opt-in was for the footer. Start the new clock layout
    // with seconds off and defer migration until the next normal save.
    if (saved.SecondsLayout !== 'inline') profile.UseSeconds = false;
    return profile;
  } catch (e) {
    return clean({});
  }
}

// One AppMessage transaction at a time. Coalesce pending data, always send
// changed settings first, and discard obsolete retries after reconfiguration.
function flush() {
  // A suspended phone can miss a Bluetooth callback. Recover on the next
  // watch request without a polling timer, ignoring any late ACK.
  var now = Date.now();
  if (sending && now >= sending.at && now - sending.at < 15000) return;
  sending = null;
  if (now < lastRequest || now - lastRequest > 15000) pendingImage = null;
  if (!(clearPrevious || pendingOptions || pendingImage)) return;
  var version = revision;
  var key = clearPrevious ? 'clear' : pendingOptions ? 'settings' : 'image';
  var payload, cached = false, imageSync = null, replay = null;
  if (key === 'clear') {
    payload = { Configured: 0 };
  } else if (key === 'settings') {
    payload = {
      JSReady: 1, Configured: options.APIServerUrl ? 1 : 0,
      MotionMode: options.MotionMode, UseSeconds: +options.UseSeconds, SwapScreens: +options.SwapScreens,
      Studio: options.Style | (options.SecondLook ? 0 : 4), DialPrefs: dialWord(options)
    };
    if (pendingSky) payload.WeatherData = weatherBytes();
  } else {
    payload = pendingImage.packet;
    cached = pendingImage.cached;
    imageSync = pendingImage.sync;
    replay = pendingImage.replay;
    pendingImage = null;
    // Sample at send time. An image queued behind a preference update
    // cannot undo the selected scene or revive disabled weather.
    if (payload.MotionData && options.Style === 2 && modernDial(platform())) payload.WeatherData = weatherBytes();
  }

  var transaction = sending = { at: now };
  function send(attempt) {
    if (transaction !== sending) return;
    if (version !== revision || Date.now() - transaction.at >= 15000) {
      sending = null;
      flush();
      return;
    }
    var finished = false;
    function finish(success) {
      if (finished || transaction !== sending) return;
      finished = true;
      if (version === revision) {
        if (!success) {
          if (attempt < 2) {
            setTimeout(function () { send(attempt + 1); }, attempt ? 600 : 200);
          } else {
            sending = null;
            if (imageSync===sync) sync.state='delivery';
            // A newer image may have arrived behind the failed transfer.
            if (key==='image' && pendingImage) flush();
          }
          return;
        }
        if (key === 'clear') clearPrevious = false;
        if (key === 'settings') pendingOptions = pendingSky = clearAgenda = false;
        if (imageSync===sync) {
          sync.deliveredAt=Date.now();
          sync.state=((payload.MotionData && (payload.MotionData[1]&2)) ||
            (payload.ContextData && (payload.ContextData[5]&128))) ? 'stale' : 'ok';
        }
        if (payload.AgendaData) agenda.accepted(payload.AgendaData);
        if (payload.ReplayData) lastReplay = replay.id;
      }
      sending = null;
      flush();
    }
    try {
      // Resample before every Bluetooth retry. Never re-send old titles
      // after a permission change or an expired calendar subscription.
      if (key !== 'clear' && agendaEnabled()) payload.AgendaData=agenda.packet(cached);
      else if (key==='settings' && clearAgenda) payload.AgendaData=[0];
      if (replay && replay.id>lastReplay) {
        payload.ReplayData = replay.data;
        // Reserve room for the event, existing weather and the agenda.
        // On this one reply the confirmed still can substitute for the walk.
        var limit = modernDial(platform()) ? 768 : 640;
        var size = 1 + Object.keys(payload).reduce(function (n,k) { return n+7+payload[k].length; },0);
        if (size>limit) payload.MotionData = payload.MotionData.slice(0,68).concat([0,0]);
      }
      Pebble.sendAppMessage(payload, function () { finish(true); }, function () { finish(false); });
    } catch (e) {
      finish(false);
    }
  }
  send(0);
}

function bytes(values, min, max) {
  return Array.isArray(values) && values.length >= min && values.length <= max &&
    values.every(function (b) { return typeof b === 'number' && b === (b & 255); });
}

// Only the shield remains. Automatic care never extends the LCD packet.
function sitterActive(packet) {
  var c = packet.ContextData, motion = packet.MotionData;
  var remaining = c && (c[11] | (c[12] << 8));
  return c && !(motion[1] & ~1) && (c[5] & 0xec) === 4 &&
    ((remaining > 0 && remaining <= 1440) || remaining === 65535) &&
    c[1] <= 4 && c[2] <= 4 && c[6] <= 7 && (c[3] < 100 || c[3] === 255) &&
    (c[4] < 100 || c[4] === 255) && ((c[7] < 24 && c[8] < 60) || (c[7] === 255 && c[8] === 255));
}

function screenMessage(data) {
  if (!data) return null;
  if (bytes(data.motion, 70, 448) && data.motion[0] === 1) {
    var value = { MotionData: data.motion };
    lastLCD = data.motion.slice(4, 68);
    if (bytes(data.context, 13, 13) && data.context[0] === 1) value.ContextData = data.context;
    previewPet = value.ContextData && !(value.ContextData[5] & 0xE8) &&
      !(data.motion[1]&6) && value.ContextData[1]<=4 && value.ContextData[2]<=4 ?
      { at: Date.now(), food: value.ContextData[1], joy: value.ContextData[2],
        asleep: !!(value.ContextData[5]&1), need: value.ContextData[6], call: !!(data.motion[1]&1) } : null;
    if (previewPet && sitterActive(value)) {
      previewPet.sitter = true;
    }
    return value;
  }
  // Older Beeplet versions return the full state. Only forward display
  // memory and the attention flag as expected by the legacy C decoder.
  var attention = data.showing_attention_icon;
  if (bytes(data.memory, 464, 464) && [0, 1, true, false].indexOf(attention) !== -1) {
    return { STATEmemory: data.memory, STATEshowing_attention_icon: +attention };
  }
  return null;
}

// Decode only the versioned payload in a watch-initiated minute request.
// Legacy RequestState=1, startup and configuration fetches carry no sample.
function powerHeader(data) {
  if (!data) return null;
  var word = 'RequestState' in data ? data.RequestState : data[messageKeys.RequestState];
  var draws = 'Draws' in data ? data.Draws : data[messageKeys.Draws];
  var v2 = (word >>> 28) === 6;
  if (typeof word !== 'number' || word !== (word >>> 0) || (!v2 && (word & 0xfc000000) !== 0x50000000) ||
      typeof draws !== 'number' || draws !== (draws & 65535)) return null;
  var percent = word & 127;
  var model = (word >>> 12) & 15;
  var steps = (word >>> 16) & 255;
  if (percent > 100 || model < 1 || model > 7 || steps > 159) return null;
  var style = (word >>> 25) & 3, mode = (word >>> 9) & 3;
  if (style > 2 || (v2 && (word & 0x8000000) && mode)) return null;
  previewPower = {percent: percent, external: !!(word & 384), at: Date.now()};
  if (!options.PowerHistory) return null;
  if (v2 && (word & 0x8000000)) mode = 4;
  return [v2 ? 2 : 1, percent, (word >>> 7) & 1, (word >>> 8) & 1, mode,
    (word >>> 11) & 1, model, steps, (word >>> 24) & 1, style, draws].join(',');
}

// The watch keeps its proven AppMessage path. Only an opted-in Dashboard
// can use the existing 13-byte snapshot, never the LCD or a power sample.
function shareContext(packet,at) {
  if (!options.Dashboard) return;
  try {
    var context=packet && packet.ContextData;
    if (!context || (packet.MotionData[1]&2) || (context[5]&128)) {
      localStorage.removeItem(CONTEXT);
      localStorage.removeItem(CACHE);
      return;
    }
    localStorage.setItem(CONTEXT,JSON.stringify({generation:options.ConnectionEpoch,at:at,
      bytes:context,profile:packet.MotionData[2]}));
  } catch (e) { /* A storage failure never delays a frame. */ }
}

function receivedReplay(state,packet) {
  var clip = state.replay;
  if (!packet.MotionData || !packet.MotionData[2] || (packet.MotionData[1]&6) ||
      options.MotionMode===2 || !bytes(clip,9,400) || clip[0]!==1) return null;
  var id = (clip[1] | (clip[2]<<8) | (clip[3]<<16) | (clip[4]<<24)) >>> 0;
  if (id<=lastReplay) return null;
  return {id:id,data:clip};
}

function requestState(data) {
  var now = Date.now();
  if (data && options.APIServerUrl) sync.watchAt=now;
  if (!options.APIServerUrl || (now >= lastRequest && now - lastRequest < 5000)) return false;
  cancelRequest();
  lastRequest = now;
  sync = Object.assign({},sync,{state:'fetching',code:0});
  pendingImage = null;
  var cached = !!data && (data.AgendaData===1 || data[messageKeys.AgendaData]===1);
  var xhr;
  try { xhr = new XMLHttpRequest(); }
  catch (e) { sync.state='network'; return false; }
  activeRequest = xhr;
  function failed(reason,code) {
    if (activeRequest!==xhr) return;
    activeRequest=null;
    sync.state=reason || 'network';
    sync.code=code || 0;
    // Use this minute's otherwise missed response for the calendar alone.
    // Never mark an unavailable pet as fresh or make another HTTP request.
    if (data && agendaEnabled() && now<=Date.now() && Date.now()-now<15000) {
      pendingImage={packet:{},cached:cached};
      flush();
    }
  }
  xhr.onerror = xhr.onabort = function () { failed('network'); };
  xhr.ontimeout = function () { failed('timeout'); };
  xhr.onload = function () {
    if (activeRequest !== xhr) return;
    if (xhr.status < 200 || xhr.status >= 300) return failed(xhr.status?'http':'network',xhr.status);
    if (Date.now() - now > 5000 || Date.now() < now) return failed('timeout');
    try {
      var state = JSON.parse(xhr.responseText);
      var packet = screenMessage(state);
      if (!packet) return failed('invalid');
      activeRequest=null;
      sync.serverAt=Date.now();
      sync.state='queued';
      pendingImage = {packet: packet, cached:cached, sync:sync,replay:receivedReplay(state,packet)};
      flush();
      shareContext(packet,now);
    } catch (e) {
      if (activeRequest===xhr) failed('invalid');
      else if (sync.state==='queued') sync.state='delivery';
    }
  };
  try {
    xhr.open('GET', options.APIServerUrl + '/state', true);
    xhr.timeout = 5000;
    xhr.setRequestHeader('x-pebble-id', options.PebbleID);
    xhr.setRequestHeader('X-Tama-Motion', '1');
    try { if (options.MotionMode!==2) xhr.setRequestHeader('X-Tama-Replay', '1'); } catch (e) {}
    try { xhr.setRequestHeader('X-Tama-Context', '1'); } catch (e) {}
    var power = powerHeader(data);
    if (power) {
      try { xhr.setRequestHeader('X-Tama-Power', power); } catch (e) { /* Optional header. */ }
    }
    xhr.send();
  } catch (e) {
    failed('network');
  }
  return true;
}

function cancelRequest() {
  var old = activeRequest;
  activeRequest = null;
  if (old && old.abort) {
    try { old.abort(); } catch (e) { /* Already detached. */ }
  }
}

Pebble.addEventListener('ready', function () {
  subscribeSky();
  agenda.subscribe(agendaEnabled(),options.HideTitles,true);
  pendingOptions = true;
  flush();
  requestState();
});

Pebble.addEventListener('appmessage', function (event) {
  var data = event && event.payload;
  if (data && typeof data === 'object' && ('RequestState' in data || messageKeys.RequestState in data)) {
    flush();
    requestState(data);
  }
});

Pebble.addEventListener('showConfiguration', function () {
  var model = platform();
  clay.config = configuration(options, modernDial(model), model === 'flint');
  clay.meta.accountToken = clay.meta.watchToken = '';
  Pebble.openURL(clay.generateUrl());
});

// Clay's getSettings would also store the raw ID in clay-settings and
// include it in the next WebView URL. Read the form fields explicitly.
Pebble.addEventListener('webviewclosed', function (event) {
  if (!event || !event.response) return;
  var next;
  try {
    var raw = event.response;
    var fields = JSON.parse(raw.charAt(0) === '{' ? raw : decodeURIComponent(raw));
    var url = fields.APIServerUrl.value.trim().replace(/\/+$/, '');
    var id = fields.PebbleID.value.trim();
    if (!id && url === options.APIServerUrl) id = options.PebbleID;
    var modern = modernDial(platform());
    var scene = modern && fields.Scene ? fields.Scene.value : options.Scene;
    if (typeof scene === 'string' && /^(?:[0-9]|10)$/.test(scene)) scene = +scene;
    var updated = dialSettings(options, true);
    configuration.dialFields(modern).forEach(function (field) {
      var item = fields[field.key];
      if (!item) return;
      var value = item.value;
      // Clay select values are strings. Do not coerce arrays, booleans or
      // unbounded numeric text into preference bits.
      if (field.choices && typeof value === 'string' && /^[0-9]$/.test(value)) value = +value;
      updated[field.key] = value;
    });
    next = clean(Object.assign(updated, {
      APIServerUrl: url, PebbleID: id, MotionMode: fields.MotionMode.value,
      UseSeconds: fields.UseSeconds.value, SwapScreens: fields.SwapScreens.value,
      Style: modern && fields.Style ? +fields.Style.value : modern && fields.Studio ? +fields.Studio.value : options.Style,
      SecondLook: modern && fields.SecondLook ? fields.SecondLook.value === true : options.SecondLook,
      Agenda: modern && fields.Agenda ? fields.Agenda.value === true : options.Agenda,
      HideTitles: modern && fields.HideTitles ? fields.HideTitles.value === true : options.HideTitles,
      Temperature: modern && fields.Temperature ? fields.Temperature.value === true : options.Temperature,
      Weather: modern && fields.Weather ? fields.Weather.value === true : options.Weather,
      Scene: scene,
      Dashboard: fields.Dashboard ? fields.Dashboard.value === true : options.Dashboard,
      PowerHistory: fields.PowerHistory ? fields.PowerHistory.value === true : options.PowerHistory
    }));
    if (url && !next.APIServerUrl) return;
    persistSettings(next);
  } catch (e) {
    return;
  }

  applySettings(next);
});

// An old 4.x account has epoch zero. A new link invalidates all menu
// confirmations and readings even if the user later returns to that account.
function persistSettings(next) {
  var changed = options.APIServerUrl !== next.APIServerUrl || options.PebbleID !== next.PebbleID;
  next.ConnectionEpoch = changed ? Math.max(Date.now(),options.ConnectionEpoch+1) : options.ConnectionEpoch;
  if (changed && options.APIServerUrl) next.Dashboard=false;
  localStorage.setItem(SETTINGS, JSON.stringify(Object.assign({SecondsLayout:'inline'}, next)));
  if (changed || !next.Dashboard) {
    try {
      localStorage.removeItem(CONTEXT);
      localStorage.removeItem(CACHE);
    } catch (e) { /* Epoch and opt-in are checked on every read. */ }
  }
}

function applySettings(next) {
  var changed = options.APIServerUrl !== next.APIServerUrl || options.PebbleID !== next.PebbleID;
  if (changed) {
    clearPrevious = !!(options.APIServerUrl && next.APIServerUrl);
    sync=emptySync();
    lastReplay=0;
    pendingImage = lastLCD = previewPet = previewPower = null;
    cancelRequest();
    lastRequest = 0;
  }
  // Sharing only changes the phone. Avoid even a settings packet or a
  // revision bump when that is the only change during motion playback.
  if (!changed && next.Dashboard!==options.Dashboard &&
      Object.keys(options).every(function(k){return k==='Dashboard' || next[k]===options[k];})) {
    options=next;
    return;
  }
  // A scene change rides the existing preferences packet. Provider
  // callbacks alone never send a packet or cause a server fetch.
  pendingSky = !!next.APIServerUrl && next.Style === 2 && modernDial(platform()) &&
    (pendingSky || options.Style !== 2 || options.Scene !== next.Scene || options.Weather !== next.Weather || options.Temperature !== next.Temperature);
  var hadAgenda=agendaEnabled();
  revision++;
  options = next;
  clearAgenda=clearAgenda || (hadAgenda && !agendaEnabled());
  subscribeSky();
  agenda.subscribe(agendaEnabled(),options.HideTitles,changed);
  pendingOptions = true;
  flush();
  if (changed) requestState();
}

// SDK 4.44 bundled page. Return only non-secret fields. Display changes
// are pushed to the current face without starting an HTTP request.
Pebble.addEventListener('configmessage', function (e) {
  var m = e.data || {}, next, id, url, sharing=options.Dashboard;
  if (m.type==='syncStatus' || m.type==='syncNow') {
    // Only a deliberate tap can issue a GET. Use the existing link,
    // throttle and queued transport. Never invent watch samples.
    var started=m.type==='syncNow' && requestState();
    e.respond({ok:m.type==='syncStatus' || !!started,sync:syncStatus()});
    return;
  }
  var model = platform(), modern = modernDial(model);
  if (m.type === 'load') {
    var weather = currentSky();
    e.respond(Object.assign(dialSettings(options, modern), modern ? {
      Agenda:options.Agenda, HideTitles:options.HideTitles, Temperature:options.Temperature,
      Degrees:Number.isInteger(weather.degrees)?weather.degrees:null,
      Style: options.Style, SecondLook: options.SecondLook, Weather: options.Weather,
      Scene: options.Scene, WeatherCode: options.Scene || weather.code, DetectedWeather: weather.code,
      Sunrise: weather.rise, Sunset: weather.set, MoonPhase: moonPhase()
    } : {}, modern ? agenda.preview() : {}, {
      APIServerUrl: options.APIServerUrl, hasId: !!options.PebbleID, Dashboard: options.Dashboard,
      MotionMode: options.MotionMode, UseSeconds: options.UseSeconds,
      SwapScreens: options.SwapScreens, PowerHistory: options.PowerHistory,
      platform: model, lcd: lastLCD, sync:syncStatus(),
      power: previewPower && Date.now()-previewPower.at<125000 ? previewPower : null,
      pet: previewPet && Date.now()-previewPet.at<125000 ? previewPet : null}));
    return;
  }
  try {
    if (m.type === 'connect') {
      url = m.APIServerUrl.trim().replace(/\/+$/, '');
      id = m.PebbleID.trim();
      if (!id && url === options.APIServerUrl) id = options.PebbleID;
      next = clean(Object.assign({}, options, {APIServerUrl: url, PebbleID: id}));
      if (url && !next.APIServerUrl) throw Error();
    } else if (m.type === 'look') {
      // Older settings pages only know a subset of the fields. Apply an
      // explicit allowlist to keep omitted options and credentials intact.
      var changes = Object.assign({}, options);
      var keys = ['MotionMode', 'UseSeconds', 'SwapScreens', 'PowerHistory', 'Dashboard'];
      if (modern) keys.push('Style', 'SecondLook', 'Weather', 'Scene', 'Agenda', 'HideTitles', 'Temperature');
      configuration.dialFields(modern).forEach(function (field) { keys.push(field.key); });
      keys.forEach(function (key) {
        if (Object.prototype.hasOwnProperty.call(m, key)) changes[key] = m[key];
      });
      next = clean(changes);
    } else throw Error();
    persistSettings(next);
    applySettings(next);
  } catch (err) { e.respond({ ok: false }); return; }
  e.respond({ok: true, hasId: !!options.PebbleID, Dashboard:options.Dashboard,
    refresh:sharing!==options.Dashboard});
});
