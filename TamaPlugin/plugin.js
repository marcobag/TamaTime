'use strict';

// Standalone, read-only RePebble source. The runtime can be new for every
// request. Keep credentials together in the phone keystore, never in the tile
// cache or a URL. Cache only the public readings, bound to this configuration.
var ACCOUNT = 'tama.connection.v1';
var CACHE = 'tama.readings.v1';
var TTL = 60000;
var pending = null;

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

async function connection() {
  var saved = await Pebble.secureStorage.getItem(ACCOUNT);
  if (!saved) return null;
  var c = JSON.parse(saved);
  return c && c.url && endpoint(c.url) === c.url && validKey(c.id) && c.generation > 0 ? c : null;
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
  if (!s || !safeText(s.name) || !(s.profile === null || safeText(s.profile)) ||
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

async function download(c) {
  var address = c.url + '/quick';
  try {
    var r = await fetch(address, {
      method: 'GET', redirect: 'error', credentials: 'omit', cache: 'no-store',
      headers: { 'x-pebble-id': c.id }
    });
    if (r.redirected || (r.url && r.url !== address)) return { error: 'Usa l’indirizzo diretto del server.' };
    if (r.status === 401 || r.status === 403) return { error: 'Controlla l’ID di TE4P.' };
    if (!r.ok) return { error: 'Controlla l’indirizzo e la versione del server Tama Link.' };
    var p = properties(await r.json());
    if (!p) return { error: 'Il server ha risposto con dati non riconosciuti.' };
    return { generation: c.generation, at: Date.now(), properties: p };
  } catch (e) {
    if (e && e.name === 'NotAllowedError') {
      return { denied: true, error: 'Consenti l’accesso al server nei permessi di Tama Link in Pebble e riprova.' };
    }
    return { error: 'Server non raggiungibile. Controlla la rete e riprova.' };
  }
}

function cache(sample) {
  try {
    if (sample) localStorage.setItem(CACHE, JSON.stringify(sample));
    else localStorage.removeItem(CACHE);
  } catch (e) { /* Cache storage is optional. */ }
}

async function current(c) {
  try {
    var cached = JSON.parse(localStorage.getItem(CACHE));
    var age = cached ? Date.now() - cached.at : NaN;
    if (age >= 0 && age < TTL && cached.generation === c.generation) return cached;
  } catch (e) { /* First read, corrupt cache, or storage unavailable. */ }
  if (pending && pending.generation === c.generation) return pending.promise;
  var job = { generation: c.generation, promise: download(c) };
  pending = job;
  try {
    var sample = await job.promise;
    if (!sample.error && (await connection() || {}).generation === c.generation) cache(sample);
    return sample;
  } finally {
    if (pending === job) pending = null;
  }
}

Pebble.registerSourceHandler(async function (request, respond) {
  if (!request || request.category !== 'tama' || request.item !== 'pet') return respond.error('PLUGIN_UNAVAILABLE');
  try {
    var c = await connection();
    if (!c) return respond.error('PLUGIN_UNAVAILABLE', 'Configura Tama Link in Pebble.');
    var sample = await current(c);
    // Do not publish a late response from a disconnected or switched account.
    if ((await connection() || {}).generation !== c.generation) return respond.error('PLUGIN_UNAVAILABLE');
    if (sample.error) return respond.error(sample.denied ? 'PERMISSION_DENIED' : 'PLUGIN_UNAVAILABLE', sample.error);
    return respond.data({
      validUntilMs: sample.at + TTL,
      instances: [{ instanceId: 'pet', properties: sample.properties }]
    });
  } catch (e) {
    return respond.error('PLUGIN_UNAVAILABLE', 'Apri le impostazioni di Tama Link in Pebble.');
  }
});

Pebble.registerConfigHandler(async function (message, respond) {
  try {
    if (message && message.type === 'disconnect') {
      await Pebble.secureStorage.removeItem(ACCOUNT);
      cache(null);
      Pebble.refreshSources(['tama/pet']);
      return respond({ connected: false, url: '' });
    }
    var saved = await connection();
    if (message && message.type === 'settings') return respond({ connected: !!saved, url: saved ? saved.url : '' });
    if (!message || message.type !== 'connect') return respond({ error: 'Richiesta non valida.' });
    var url = endpoint(message.url);
    if (!url) return respond({ error: 'Usa un indirizzo HTTPS che termini con /watchface. HTTP è ammesso solo in rete locale.' });
    var id = typeof message.id === 'string' ? message.id.trim() : '';
    if (!id && saved && saved.url === url) id = saved.id;
    if (!validKey(id)) return respond({ error: 'Inserisci l’ID di TE4P per questo indirizzo.' });
    var next = { url: url, id: id, generation: Math.max(Date.now(), saved ? saved.generation + 1 : 1) };
    // Test a new connection before replacing working credentials.
    var sample = await download(next);
    if (sample.error) return respond({ error: sample.error });
    await Pebble.secureStorage.setItem(ACCOUNT, JSON.stringify(next));
    cache(sample);
    Pebble.refreshSources(['tama/pet']);
    return respond({ connected: true, url: url, name: sample.properties.name.longText.text,
      status: sample.properties.stato.longText.text });
  } catch (e) {
    return respond({ error: 'Archivio sicuro non disponibile. Controlla che l’app Pebble sia aggiornata.' });
  }
});
