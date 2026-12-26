'use strict';

// Shares the watchface's existing per-UUID profile with PKJS. No credentials
// cross a plugin source, action result, configuration reply or AppMessage.
var SETTINGS = 'TAMATIME_LINK';
var CACHE = 'beeplet.readings.v5';
var CONTEXT = 'beeplet.context.v5';
var OFFER = 'beeplet.care.v5';
var TTL = 60000;
var actions = ['meal','game','clean','medicine','sitter'];
var pending = null;
var applying = false;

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

function connection() {
  var s = JSON.parse(localStorage.getItem(SETTINGS) || '{}') || {};
  var url = endpoint(s.APIServerUrl);
  if (!url || !validKey(s.PebbleID)) return null;
  return {url:url, id:s.PebbleID, generation:s.ConnectionEpoch || 0, share:s.Dashboard === true};
}

function same(c, sharing) {
  var now = connection();
  return now && now.url === c.url && now.id === c.id && now.generation === c.generation &&
    (!sharing || now.share);
}

function text(short, long) {
  return { shortText: { text: short }, longText: { text: long || short } };
}

function label(value) {
  var letters = Array.from(value);
  return text(letters.length > 7 ? letters.slice(0, 6).join('') + '…' : value, value);
}

function need(value) {
  var short = { 'Spegni la luce': 'Luce', 'Giochiamo?': 'Gioco', 'Disciplina': 'Regole', 'Medicina': 'Cure', 'Ti cerca': 'Chiama' };
  return Object.prototype.hasOwnProperty.call(short, value) ? text(short[value], value) : label(value);
}

function meter(value) {
  var result = text(value + '/4', value + ' su 4');
  result.numericValue = { value: value, min: 0, max: 4, unit: '/4' };
  return result;
}

function reading(value, unit, long) {
  var result = text(value + unit, long);
  result.numericValue = { value: value, unit: unit };
  return result;
}

function validNumber(value, max) {
  return value === null || (Number.isInteger(value) && value >= 0 && value <= max);
}

function safeText(value) {
  return typeof value === 'string' && value.trim() && value.length <= 64 && !/[\x00-\x1f\x7f]/.test(value);
}

// Never spread a server reply into an instance. A missing measurement (e.g.
// an egg) is absent rather than zero. A stale copy has no live gauges.
function properties(s) {
  if (!s || ['alive','egg','dead','unknown'].indexOf(s.life)<0 ||
      !safeText(s.name) || !(s.profile === null || safeText(s.profile)) ||
      !['asleep', 'sick', 'paused', 'stale', 'sitter'].every(function (k) { return typeof s[k] === 'boolean'; }) ||
      !validNumber(s.food, 4) || !validNumber(s.happiness, 4) ||
      !validNumber(s.age, 999) || !validNumber(s.weight, 999) ||
      !(s.need === null || safeText(s.need)) ||
      !(s.wake === null || (typeof s.wake === 'string' && /^(?:[01]\d|2[0-3]):[0-5]\d$/.test(s.wake))) ||
      !(s.until === null || (Number.isSafeInteger(s.until) && s.until > 0))) return null;

  var p = { name: label(s.name) };
  if (s.profile) p.profilo = label(s.profile);
  if (s.stale) {
    p.stato = text('Attesa', 'Dati non aggiornati');
    return p;
  }
  if (s.life === 'egg' || s.life === 'unknown') {
    p.stato = s.life === 'egg' ? text('Uovo', 'In attesa della schiusa') : text('Attesa', 'Stato sconosciuto');
    return p;
  }
  if (s.age !== null) {
    var age = s.age + (s.age === 1 ? ' anno' : ' anni');
    p.eta = reading(s.age, 'a', age);
    p.scheda = text(Array.from(s.name).slice(0, 6 - String(s.age).length).join('') + ' ' + s.age, s.name + ' · ' + age);
  }
  if (s.life === 'dead') {
    p.stato = text('Addio', 'La partita è finita');
    return p;
  }
  p.stato = s.paused ? text('Pausa', 'Gioco in pausa') :
    s.sick ? text('Malato', 'Ha bisogno di cure') :
    s.asleep ? text('Dorme', 'Sta dormendo') :
    s.need ? need(s.need) :
    s.sitter ? text('Sitter', 'Con il sitter') : text('OK', 'Nessuna richiesta');
  p.bisogno = s.need ? need(s.need) : text('Nessuno', 'Nessuna richiesta');
  p.sitter = s.sitter ? text('Attivo', 'Sitter attivo') : text('Spento', 'Sitter disattivato');
  p.sitter.boolean = { value: s.sitter };
  if (s.sitter && s.until !== null) p.fine_sitter = { timestamp: { value: Math.floor(s.until / 1000) } };
  if (s.food !== null) p.sazieta = meter(s.food);
  if (s.happiness !== null) p.felicita = meter(s.happiness);
  if (Number.isInteger(s.evolutionMinutes) && s.evolutionMinutes > 0 && s.evolutionMinutes < 65535) {
    var minutes = s.evolutionMinutes;
    p.evoluzione = text(minutes < 60 ? '~' + minutes + 'm' : '~' + Math.floor(minutes / 60) + 'h',
      'Evoluzione stimata tra ' + minutes + ' min');
    p.evoluzione.numericValue = { value: minutes, unit: ' min' };
  }
  if (s.weight !== null && (s.profile === 'P1' || s.profile === 'P2')) {
    p.peso = reading(s.weight, s.profile === 'P2' ? ' g' : ' oz');
  }
  if (s.food !== null || s.happiness !== null || s.age !== null) {
    p.salute = s.sick ? text('Malato', 'Ha bisogno di cure') : text('Sano', 'In salute');
    p.sonno = s.asleep ? text('Dorme', 'Sta dormendo') : text('Sveglio');
    p.sonno.boolean = { value: s.asleep };
    if (s.wake) p.risveglio = text(s.wake, 'Sveglia alle ' + s.wake);
  }
  return p;
}

// Only the two exact quick endpoints are used here. Consumers cannot set a
// URL, header, raw request body or server revision.
async function quick(c, command) {
  var url = c.url + '/quick';
  var options = { method:command ? 'POST' : 'GET', redirect:'error', credentials:'omit',
    cache:'no-store', headers:{ 'x-pebble-id':c.id } };
  if (command) {
    options.headers['Content-Type']='application/json';
    options.body=JSON.stringify(command);
  }
  var result=await fetch(url,options);
  if (result.redirected || (result.url && result.url!==url)) throw Error();
  if (result.status===401 || result.status===403) throw {code:'AUTH_REQUIRED'};
  if (!result.ok) throw Error();
  var data=await result.json();
  if (!same(c,false)) throw Error();
  return data;
}

function read(key) {
  try { return JSON.parse(localStorage.getItem(key)); } catch (e) { return null; }
}

function recent(sample,c) {
  var age=sample && Date.now()-sample.at;
  return sample && sample.generation===c.generation && age>=0 && age<TTL;
}

function storeReadings(c,raw,started) {
  var props=properties(raw);
  if (!props) return null;
  var sample={at:started,generation:c.generation,properties:props};
  if (c.share && same(c,true)) {
    try {
      var last=read(CACHE);
      if (!recent(last,c) || last.at<=started) localStorage.setItem(CACHE,JSON.stringify(sample));
    } catch (e) { /* Caching is optional. */ }
  }
  return sample;
}

// The existing motion response contains a 13-byte public status record.
// Serve requested vitals directly when complete. Never infer a name, a
// missing gauge or the exact sitter end time from that compact record.
function fromContext(c,fields,sample) {
  if (!recent(sample,c) || !Array.isArray(fields) || !fields.length) return null;
  var d=sample.bytes;
  if (!Array.isArray(d) || d.length!==13 || d[0]!==1 ||
      !d.every(function(n){return Number.isInteger(n) && n>=0 && n<=255;})) return null;
  var flags=d[5], eta=d[9]+256*d[10];
  var needs=[null,'Medicina','Spegni la luce','Ho fame','Giochiamo?','Disciplina','Pulizia','Ti cerca'];
  if (d[6]>=needs.length || (flags&224) || d[1]>4 || d[2]>4) return null;
  function two(n) { return (n<10?'0':'')+n; }
  var p=properties({name:'-',profile:sample.profile===1?'P1':sample.profile===2?'P2':null,
    life:'alive',food:d[1],happiness:d[2],age:d[3]===255?null:d[3],weight:d[4]===255?null:d[4],
    asleep:!!(flags&1),sick:!!(flags&2),sitter:!!(flags&4),paused:!!(flags&8),stale:false,
    need:needs[d[6]],until:null,evolutionMinutes:eta===65535?null:eta,
    wake:d[7]<24 && d[8]<60?two(d[7])+':'+two(d[8]):null});
  if (!p) return null;
  delete p.name;
  delete p.scheda;
  if (!fields.every(function(f){return typeof f==='string' && Object.prototype.hasOwnProperty.call(p,f);})) return null;
  return {at:sample.at, generation:c.generation, properties:p};
}

async function current(c,fields) {
  var previous=read(CACHE), context=read(CONTEXT);
  // A newer compact observation supersedes the whole older snapshot, even
  // when it describes an egg or is missing one of the requested fields.
  if (recent(previous,c) && previous.properties &&
      (!recent(context,c) || context.at<=previous.at)) return previous;
  var compact=fromContext(c,fields,context);
  if (compact) return compact;
  if (pending && pending.generation===c.generation) return pending.promise;
  var started=Date.now();
  var job={generation:c.generation,promise:quick(c,null).then(function(d){
    if (!same(c,true)) return null;
    var latest=read(CONTEXT), last=read(CACHE);
    if ((recent(latest,c) && latest.at>started) || (recent(last,c) && last.at>started)) return null;
    return storeReadings(c,d,started);
  })};
  pending=job;
  try { return await job.promise; }
  finally { if (pending===job) pending=null; }
}

Pebble.registerSourceHandler(async function(request, respond) {
  if (!request || request.category!=='tama' || request.item!=='pet') return respond.error('PLUGIN_UNAVAILABLE');
  try {
    var c=connection();
    if (!c || !c.share) return respond.data({instances:[]});
    var sample=await current(c,request.properties);
    if (!same(c,true)) return respond.data({instances:[]});
    if (!recent(sample,c)) return respond.error('PLUGIN_UNAVAILABLE');
    return respond.data({validUntilMs:sample.at+TTL,instances:[{instanceId:'pet',properties:sample.properties}]});
  } catch (e) {
    // quick() may have noticed a logout or switch before returning a sample.
    try { if (c && !same(c,true)) return respond.data({instances:[]}); }
    catch (ignored) { return respond.data({instances:[]}); }
    if (e && e.name==='NotAllowedError') return respond.error('PERMISSION_DENIED');
    return respond.error('PLUGIN_UNAVAILABLE','Controlla il collegamento di Beeplet.');
  }
});

function validQuick(d) {
  return d && Array.isArray(d.available) && d.available.every(function(a){return actions.indexOf(a)>=0;}) &&
    ['alive','egg','dead','unknown'].indexOf(d.life)>=0 && (d.reason===null || safeText(d.reason)) &&
    (d.active===null || safeText(d.active)) &&
    (d.revision===null || typeof d.revision==='string' && /^[a-f0-9]{32}$/.test(d.revision)) &&
    safeText(d.name) && validNumber(d.food,4) && validNumber(d.happiness,4) &&
    ['paused','stale','sick','asleep','sitter'].every(function(k){return typeof d[k]==='boolean';});
}

function forCare(d,ticket) {
  var last=d.last, result=null;
  if (last && actions.indexOf(last.action)>=0 && Number.isSafeInteger(last.at) &&
      ['done','lost','failed','interrupted'].indexOf(last.result)>=0)
    result={action:last.action,at:last.at,result:last.result};
  // Keep the response small. In particular never forward revision or other
  // unrecognised server fields in the action's public text.
  var allowed=['paused','conflict','busy','watch','unsupported','stale','unavailable','away','storage'];
  return {name:Array.from(d.name).slice(0,15).join(''),food:d.food,happiness:d.happiness,
    paused:d.paused,stale:d.stale,sick:d.sick,asleep:d.asleep,sitter:d.sitter,
    active:d.active===null?null:actions.indexOf(d.active)>=0?d.active:'busy',
    reason:allowed.indexOf(d.reason)>=0?d.reason:d.reason?'unavailable':null,
    available:ticket?d.available:[],last:result,ticket:ticket,
    accepted:typeof d.accepted==='boolean'?d.accepted:undefined};
}

// The public ticket only correlates a menu with a confirmation. Access is
// controlled by PetCare + InvokeAction, and the server still authorizes each
// operation with a one-use revision held solely in the plugin keystore.
async function issue(c,d,started) {
  var enabled=!!(d.life==='alive' && d.revision && !d.active && !d.reason && !d.paused && !d.stale && d.available.length);
  var id=enabled ? started.toString(36)+'_'+Math.random().toString(36).slice(2) : null;
  if (id) {
    await Pebble.secureStorage.setItem(OFFER,JSON.stringify({id:id,at:started,generation:c.generation,
      revision:d.revision,available:d.available}));
  } else await Pebble.secureStorage.removeItem(OFFER);
  return id;
}

async function lookup(c,ticket,write) {
  var offer=JSON.parse(await Pebble.secureStorage.getItem(OFFER) || 'null');
  if (!offer || offer.id!==ticket || offer.generation!==c.generation) return null;
  var elapsed=Date.now()-offer.at;
  if (!(elapsed>=0 && elapsed<(write?70000:180000))) return null;
  if (write ? offer.used : !offer.used) return null;
  return offer;
}

// The dispatcher may queue a confirmation behind a slow source request.
// Both sides run on the same phone clock. Drop it before the caller times out.
function inTime(sentAt) {
  var elapsed=Date.now()-Number(sentAt);
  return typeof sentAt==='string' && /^[0-9]{1,15}$/.test(sentAt) && elapsed>=0 && elapsed<8500;
}

Pebble.registerActionHandler(async function(request,respond) {
  var action=request && request.action, a=request && request.args || {};
  var write=action==='care_apply', check=!write && Object.prototype.hasOwnProperty.call(a,'ticket');
  if (!write && action!=='care_status') return respond.error('INVALID_REQUEST');
  if (typeof a!=='object' || Array.isArray(a) || Object.keys(a).length!==(write?3:check?1:0) ||
      ((write || check) && !(typeof a.ticket==='string' && /^[A-Za-z0-9_-]{1,64}$/.test(a.ticket))) ||
      (write && (applying || !inTime(a.sentAt) || actions.indexOf(a.action)<0))) return respond.error('INVALID_ARGS');
  var posted=false;
  if (write) applying=true;
  try {
    var c=connection(), started=Date.now(), command=null;
    if (!c) return respond.error('AUTH_REQUIRED','Configura il quadrante Beeplet.');
    if (write || check) {
      var offer=await lookup(c,a.ticket,write);
      if (!offer || !same(c,false)) return respond.error('INVALID_ARGS');
      if (write) {
        if (offer.available.indexOf(a.action)<0) return respond.error('INVALID_ARGS');
        command={action:a.action,revision:offer.revision};
        // Consume before the POST. A missing response cannot replay a care.
        await Pebble.secureStorage.setItem(OFFER,JSON.stringify({id:offer.id,at:offer.at,
          generation:c.generation,used:true}));
        if (!same(c,false) || !inTime(a.sentAt)) return respond.error('INVALID_ARGS');
        try {
          localStorage.removeItem(CONTEXT);
          localStorage.setItem(CACHE,JSON.stringify({generation:c.generation,at:started}));
        } catch (e) {}
        posted=true;
      }
    }
    var data=await quick(c,command);
    if (!validQuick(data) || Date.now()-started>10000 || Date.now()<started) throw Error();
    var ticket=null;
    if (!write && !check) ticket=await issue(c,data,started);
    if (!same(c,false)) throw Error();
    if (c.share) storeReadings(c,data,started);
    var result={text:JSON.stringify(forCare(data,ticket))};
    if (c.share && !data.active && (check || (write && data.accepted===true))) result.refreshed=['tama/pet'];
    return respond.ok(result);
  } catch (e) {
    // A timed-out POST may have succeeded. Never ask the client to retry it.
    if (!posted && e && e.name==='NotAllowedError') return respond.error('PERMISSION_DENIED');
    if (!posted && e && e.code==='AUTH_REQUIRED') return respond.error('AUTH_REQUIRED');
    return respond.error('UNKNOWN','Verifica lo stato in Beeplet.');
  } finally {
    if (write) applying=false;
  }
});

// A plugin-only settings session can exist when the dial is not running.
// It can read a status flag, never edit or disclose the connection.
Pebble.registerConfigHandler(function(message,respond) {
  if (message && message.type==='refresh') {
    try { Pebble.refreshSources(['tama/pet']); } catch (e) { /* Tiles also expire. */ }
  }
  try { return respond({connected:!!connection()}); }
  catch(e) { return respond({connected:false}); }
});
