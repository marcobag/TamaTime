'use strict';

var Clay = require('@rebble/clay');
var configuration = require('./config');
var messageKeys = require('message_keys');
var SETTINGS = 'TAMATIME_LINK';
var options = loadOptions();
var clay = new Clay(configuration(options), validateForm, { autoHandleEvents: false });
var activeRequest = null;
var lastRequest = 0;
var sending = null;
var pendingImage = null;
var pendingOptions = false;
var clearPrevious = false;
var revision = 0;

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

function clean(input) {
  var url = typeof input.APIServerUrl === 'string' ? input.APIServerUrl.trim().replace(/\/+$/, '') : '';
  var id = typeof input.PebbleID === 'string' ? input.PebbleID.trim() : '';
  // Never query /pebble/state or /state: they can transfer control of the game.
  if (!/^https?:\/\/(?:[a-zA-Z0-9._-]+|\[[a-fA-F0-9:.]+\])(?::\d{1,5})?(?:\/[a-zA-Z0-9_~-]+)*\/watchface$/.test(url) ||
      /\/pebble\//i.test(url) || url.length > 512 || !/^[\x21-\x7e]{1,512}$/.test(id)) {
    url = '';
    id = '';
  }
  var mode = Number(input.MotionMode);
  return {
    APIServerUrl: url, PebbleID: id, MotionMode: mode === 1 || mode === 2 || mode === 3 ? mode : 0,
    UseSeconds: input.UseSeconds === true, SwapScreens: input.SwapScreens === true,
    Studio: input.Studio === undefined || input.Studio === true,
    PowerHistory: input.PowerHistory === undefined || input.PowerHistory === true
  };
}

function loadOptions() {
  try {
    return clean(JSON.parse(localStorage.getItem(SETTINGS)) || {});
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
  var payload;
  if (key === 'clear') {
    payload = { Configured: 0 };
  } else if (key === 'settings') {
    payload = {
      JSReady: 1, Configured: options.APIServerUrl ? 1 : 0,
      MotionMode: options.MotionMode, UseSeconds: +options.UseSeconds, SwapScreens: +options.SwapScreens,
      Studio: +options.Studio
    };
  } else {
    payload = pendingImage;
    pendingImage = null;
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
          }
          return;
        }
        if (key === 'clear') clearPrevious = false;
        if (key === 'settings') pendingOptions = false;
      }
      sending = null;
      flush();
    }
    try {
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

function screenMessage(data) {
  if (!data) return null;
  if (bytes(data.motion, 70, 448) && data.motion[0] === 1) {
    return { MotionData: data.motion };
  }
  // Older Tama Link versions return the full state. Only forward display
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
  if (!data || !options.PowerHistory) return null;
  var word = 'RequestState' in data ? data.RequestState : data[messageKeys.RequestState];
  var draws = 'Draws' in data ? data.Draws : data[messageKeys.Draws];
  if (typeof word !== 'number' || word !== (word >>> 0) || (word & 0xfc000000) !== 0x50000000 ||
      typeof draws !== 'number' || draws !== (draws & 65535)) return null;
  var percent = word & 127;
  var model = (word >>> 12) & 15;
  var steps = (word >>> 16) & 255;
  if (percent > 100 || model < 1 || model > 7 || steps > 159) return null;
  return [1, percent, (word >>> 7) & 1, (word >>> 8) & 1, (word >>> 9) & 3,
    (word >>> 11) & 1, model, steps, (word >>> 24) & 1, (word >>> 25) & 1, draws].join(',');
}

function requestState(data) {
  var now = Date.now();
  if (!options.APIServerUrl || (now >= lastRequest && now - lastRequest < 5000)) return;
  cancelRequest();
  lastRequest = now;
  var xhr = new XMLHttpRequest();
  activeRequest = xhr;
  function failed() {
    if (activeRequest === xhr) activeRequest = null;
  }
  xhr.onerror = xhr.onabort = xhr.ontimeout = failed;
  xhr.onload = function () {
    if (activeRequest !== xhr) return;
    activeRequest = null;
    if (xhr.status < 200 || xhr.status >= 300 || Date.now() - now > 5000) return;
    try {
      pendingImage = screenMessage(JSON.parse(xhr.responseText));
      flush();
    } catch (e) {
      // Keep the last confirmed picture. The watch tracks its expiry.
    }
  };
  try {
    xhr.open('GET', options.APIServerUrl + '/state', true);
    xhr.timeout = 5000;
    xhr.setRequestHeader('x-pebble-id', options.PebbleID);
    xhr.setRequestHeader('X-Tama-Motion', '1');
    var power = powerHeader(data);
    if (power) {
      try { xhr.setRequestHeader('X-Tama-Power', power); } catch (e) { /* Optional header. */ }
    }
    xhr.send();
  } catch (e) {
    failed();
  }
}

function cancelRequest() {
  var old = activeRequest;
  activeRequest = null;
  if (old && old.abort) {
    try { old.abort(); } catch (e) { /* Already detached. */ }
  }
}

Pebble.addEventListener('ready', function () {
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
  clay.config = configuration(options);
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
    next = clean({
      APIServerUrl: url, PebbleID: id, MotionMode: fields.MotionMode.value,
      UseSeconds: fields.UseSeconds.value, SwapScreens: fields.SwapScreens.value,
      Studio: fields.Studio ? fields.Studio.value === true : options.Studio,
      PowerHistory: fields.PowerHistory ? fields.PowerHistory.value === true : options.PowerHistory
    });
    if (url && !next.APIServerUrl) return;
    localStorage.setItem(SETTINGS, JSON.stringify(next));
  } catch (e) {
    return;
  }

  var changed = options.APIServerUrl !== next.APIServerUrl || options.PebbleID !== next.PebbleID;
  if (changed) {
    clearPrevious = !!(options.APIServerUrl && next.APIServerUrl);
    pendingImage = null;
    cancelRequest();
    lastRequest = 0;
  }
  revision++;
  options = next;
  pendingOptions = true;
  flush();
  if (changed) requestState();
});
