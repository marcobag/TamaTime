'use strict';

const test = require('node:test');
const assert = require('node:assert/strict');
const fs = require('node:fs');
const path = require('node:path');
const vm = require('node:vm');

const ROOT = path.join(__dirname, '../TamaTime');
const URL_BASE = 'https://tama.example/tama-link/watchface';
const ID = 'my-private-watch-id';
const valid = { APIServerUrl: URL_BASE, PebbleID: ID, MotionMode: '0',
  SwapScreens: false, UseSeconds: false };
const image = [1, ...Array(69).fill(0)];
const bundle = process.env.PBW_PATH && require('node:child_process').execFileSync('unzip',
  ['-p', path.resolve(process.env.PBW_PATH), 'pebble-js-app.js'], {encoding: 'utf8'});

// Exercise the same Clay package loaded by the SDK. No live Pebble or server.
function phone(saved = valid, rejectPower = false, platform = 'emery', start = 100000) {
  const handlers = {}, sent = [], pending = [], requests = [], timers = [], logs = [], urls = [];
  const subscriptions = [];
  const store = new Map([['TAMATIME_LINK', JSON.stringify(saved)]]);
  const keys = { RequestState: 10007, Draws: 10014, AgendaData: 10020 };
  let now = start;
  function emit(name, event) {
    for (const fn of handlers[name] || []) fn(event);
  }
  class Xhr {
    constructor() { this.headers = {}; }
    open(method, url) { this.method = method; this.url = url; }
    setRequestHeader(k, v) {
      if (rejectPower && k === 'X-Tama-Power') throw new Error('Rejected optional header');
      this.headers[k] = v;
    }
    send() { requests.push(this); }
    abort() { this.aborted = true; this.onabort(); }
    respond(data, status = 200) {
      this.status = status;
      this.responseText = typeof data === 'string' ? data : JSON.stringify(data);
      this.onload();
    }
  }
  const modules = { message_keys: keys };
  const ctx = vm.createContext({
    require(name) { assert.ok(modules[name], name); return modules[name]; },
    XMLHttpRequest: Xhr,
    console: { log: (...args) => logs.push(args), error: (...args) => logs.push(args) },
    localStorage: { getItem: k => store.get(k) || null, setItem: (k, v) => store.set(k, v), removeItem:k=>store.delete(k) },
    setTimeout(fn) { timers.push(fn); },
    Date: class extends Date { static now() { return now; } },
    Pebble: {
      getActiveWatchInfo() { return {platform}; },
      subscribeToSource(c) {
        assert.ok(c.item==='location' || c.item==='event');
        const source = {config:c, stopped:false};
        subscriptions.push(source);
        if (c.item==='location') c.onData({instances:[{properties:{ condition_code:{shortText:{text:'light_rain'}} }}]});
        return {unsubscribe(){source.stopped=true;}};
      },
      addEventListener(name, fn) { (handlers[name] ||= []).push(fn); },
      sendAppMessage(packet, ack, nack) {
        assert.equal(pending.length, 0, 'watch transactions must be serialized');
        sent.push(structuredClone(packet));
        pending.push([ack, nack]);
      },
      getAccountToken: () => 'private-account-token',
      getWatchToken: () => 'private-watch-token',
      openURL(url) { urls.push(decodeURIComponent(url)); }
    }
  });
  function load(file) {
    const src = fs.readFileSync(path.join(ROOT, file), 'utf8');
    const mod = {exports: {}};
    vm.runInContext('(function(module, exports){' + src + '\n})', ctx, {filename: file})(mod, mod.exports);
    return mod.exports;
  }
  if (bundle) {
    vm.runInContext(bundle, ctx, {filename: 'pebble-js-app.js'});
  } else {
    modules['@rebble/clay'] = load('node_modules/@rebble/clay/src/js/index.js');
    modules['./agenda'] = load('src/pkjs/agenda.js');
    modules['./config'] = load('src/pkjs/config.js');
    load('src/pkjs/index.js');
  }
  emit('ready');
  return {
    sent, requests, timers, logs, urls, emit, pending, store, subscriptions,
    config(data) {
      let result;
      emit('configmessage', {data, respond(out) { result = structuredClone(out); }});
      return result;
    },
    ack() { pending.shift()[0](); },
    nack() { pending.shift()[1](); },
    advance(ms) { now += ms; },
    request(time = 60000, payload = {RequestState: 1}) {
      now += time;
      emit('appmessage', {payload});
    },
    save(values, encode = true) {
      const fields = Object.entries({...valid, ...values}).map(([k, value]) => [k, {value}]);
      const raw = JSON.stringify(Object.fromEntries(fields));
      emit('webviewclosed', {response: encode ? encodeURIComponent(raw) : raw});
    }
  };
}

test('new install starts in wrist mode, no request before setup, Clay choices persist', () => {
  const p = phone(null);
  assert.deepEqual(p.sent, [{JSReady: 1, Configured: 0, MotionMode: 0, UseSeconds: 0, SwapScreens: 0, Studio: 1, DialPrefs: 0}]);
  p.ack();
  p.request();
  assert.equal(p.requests.length, 0);
  p.save({APIServerUrl: URL_BASE + '/', MotionMode: '1', UseSeconds: true, SwapScreens: true});
  assert.deepEqual(p.sent.at(-1), {JSReady: 1, Configured: 1, MotionMode: 1, UseSeconds: 1, SwapScreens: 1, Studio: 1, DialPrefs: 0});
  assert.equal(p.requests.length, 1);
  p.ack();
  p.save({PebbleID: '', MotionMode: '2'}, false);
  assert.equal(p.sent.at(-1).MotionMode, 2);
  assert.equal(p.requests.length, 1, 'changing mode does not poll the server');
  const restarted = phone(JSON.parse(p.store.get('TAMATIME_LINK')));
  assert.equal(restarted.sent[0].MotionMode, 2);
  assert.equal(restarted.requests[0].headers['x-pebble-id'], ID);
  restarted.emit('showConfiguration');
  const html = restarted.urls[0];
  assert.ok(html.startsWith('data:text/html;charset=utf-8,'));
  for (const label of ['Beeplet', 'Al gesto del polso', 'Sempre in movimento', 'Statico', 'ID salvato', 'Alla luce',
    'Stile Studio', 'Storico batteria', '7 giorni']) {
    assert.ok(html.includes(label));
  }
  for (const secret of [ID, 'private-account-token', 'private-watch-token']) {
    assert.ok(!html.includes(secret));
  }
});

test('5.6 starts with seconds off and remembers the new opt-in through live settings and Clay', () => {
  const legacy = {...valid, UseSeconds:true, Style:2, Weather:true, MotionMode:1,
    SwapScreens:true, Dashboard:true, PowerHistory:false, ConnectionEpoch:123, LowPower:true};
  for (const model of ['emery','gabbro','flint','basalt','chalk','diorite','aplite']) {
    const p = phone(legacy, false, model);
    assert.equal(p.sent[0].UseSeconds, 0);
    assert.equal(p.sent[0].DialPrefs, 1 << 20);
    assert.equal(p.config({type:'load'}).UseSeconds, false);
    assert.equal(p.store.get('TAMATIME_LINK'), JSON.stringify(legacy));
    p.ack();
    p.config({type:'look', DateView:3});
    assert.equal(p.sent.at(-1).UseSeconds, 0);
    p.ack();
    const profile = JSON.parse(p.store.get('TAMATIME_LINK'));
    for (const [k,v] of Object.entries(legacy)) assert.equal(profile[k], k==='UseSeconds' ? false : v, k);
    assert.equal(phone(profile, false, model).sent[0].UseSeconds, 0);
    p.config({type:'look', UseSeconds:true});
    assert.equal(p.sent.at(-1).UseSeconds, 1);
    p.ack();
    p.config({type:'look', BatteryView:2});
    assert.equal(p.sent.at(-1).UseSeconds, 1);
    assert.equal(p.requests.length, 1);
    assert.equal(p.timers.length, 0);
    const next = phone(JSON.parse(p.store.get('TAMATIME_LINK')), false, model);
    assert.equal(next.sent[0].UseSeconds, 1);
    assert.equal(next.config({type:'load'}).UseSeconds, true);
    next.ack();
    next.save({PebbleID:'', UseSeconds:false});
    assert.equal(phone(JSON.parse(next.store.get('TAMATIME_LINK'))).sent[0].UseSeconds, 0);
    next.ack();
    next.save({PebbleID:'', UseSeconds:true});
    assert.equal(phone(JSON.parse(next.store.get('TAMATIME_LINK'))).sent[0].UseSeconds, 1);
    assert.equal(next.requests.length, 1);
  }
});

test('one read-only fetch at startup, no overlapping fetch or watch transfer, no secrets', () => {
  const p = phone();
  const first = p.requests[0];
  assert.equal(first.method, 'GET');
  assert.equal(first.url, URL_BASE + '/state');
  assert.deepEqual(first.headers, {'x-pebble-id': ID, 'X-Tama-Motion': '1', 'X-Tama-Context': '1', 'X-Tama-Replay': '1'});
  assert.equal(first.timeout, 5000);
  p.request(100);
  first.respond({motion: image, memory: [123], personal: 'private-state'});
  assert.equal(p.sent.length, 1);
  p.ack();
  assert.deepEqual(p.sent[1], {MotionData: image});
  p.ack();
  p.request(50);
  assert.equal(p.requests.length, 1);
  p.request(60000, {10007: 1});
  assert.equal(p.requests.length, 2);
  assert.deepEqual(p.requests[1].headers, first.headers);
  assert.equal(p.timers.length, 0);
  for (const secret of [URL_BASE, ID, 'private-state']) assert.ok(!JSON.stringify(p.sent).includes(secret));
  assert.deepEqual(p.logs, []);
});

test('watch activity rides one minute fetch, supports named and numeric keys and never replays', () => {
  const p = phone({...valid, MotionMode: '1', SwapScreens: true});
  assert.equal(p.sent[0].MotionMode, 1);
  assert.equal(p.sent[0].SwapScreens, 1);
  assert.equal(p.sent[0].Studio, 1);
  p.ack();
  const samples = [
    [{RequestState: 0x50001000, Draws: 0}, '1,0,0,0,0,0,1,0,0,0,0'],
    [{10007: 0x539f2fcd, 10014: 65535}, '1,77,1,1,3,1,2,159,1,1,65535'],
    [{RequestState: 0x50027564, Draws: 1}, '1,100,0,1,2,0,7,2,0,0,1'],
    [{RequestState: 0x52321263, Draws: 60}, '1,99,0,0,1,0,1,50,0,1,60']
  ];
  p.request(100, samples[0][0]);
  assert.equal(p.requests.length, 1);
  for (const [payload, header] of samples) {
    p.request(60000, payload);
    const xhr = p.requests.at(-1);
    assert.equal(xhr.url, URL_BASE + '/state');
    assert.deepEqual(xhr.headers, {'x-pebble-id': ID, 'X-Tama-Motion': '1', 'X-Tama-Context': '1', 'X-Tama-Replay': '1', 'X-Tama-Power': header});
    xhr.ontimeout();
  }
  p.request();
  assert.equal(p.requests.at(-1).headers['X-Tama-Power'], undefined);
  assert.equal(p.requests.length, samples.length + 2);
  assert.equal(p.sent.length, 1);
  assert.equal(p.timers.length, 0);
  assert.equal(p.store.size, 1);
  assert.deepEqual(p.logs, []);
});

test('Beeplet restores the 4.0 connection, full-time motion and Living World on startup', () => {
  const p = phone({...valid, MotionMode: 1, Style: 2, SecondLook: true, SwapScreens: true, PowerHistory: false});
  assert.deepEqual(p.sent, [{JSReady: 1, Configured: 1, MotionMode: 1, UseSeconds: 0, SwapScreens: 1, Studio: 2, DialPrefs: 0}]);
  assert.equal(p.requests.length, 1);
  assert.equal(p.requests[0].url, URL_BASE + '/state');
  assert.equal(p.requests[0].headers['x-pebble-id'], ID);
  assert.equal(p.requests[0].headers['X-Tama-Power'], undefined);
  assert.equal(p.store.size, 1);
});

test('light mode and privacy settings survive upgrade, restart and older config forms', () => {
  const p = phone();
  p.ack();
  p.save({PebbleID: '', MotionMode: '3', Studio: false, PowerHistory: false});
  assert.deepEqual(p.sent.at(-1), {JSReady: 1, Configured: 1, MotionMode: 3, UseSeconds: 0, SwapScreens: 0, Studio: 0, DialPrefs: 0});
  p.ack();
  p.save({PebbleID: '', MotionMode: '3'});
  assert.equal(p.requests.length, 1);
  const restarted = phone(JSON.parse(p.store.get('TAMATIME_LINK')));
  assert.deepEqual(restarted.sent[0], p.sent.at(-1));
  restarted.ack();
  const data = {RequestState: 0x539f2fcd, Draws: 8};
  restarted.request(60000, data);
  assert.deepEqual(restarted.requests[1].headers, {'x-pebble-id': ID, 'X-Tama-Motion': '1', 'X-Tama-Context': '1', 'X-Tama-Replay': '1'});
  restarted.save({PebbleID: '', Studio: true, PowerHistory: true});
  assert.equal(restarted.requests.length, 2);
  restarted.ack();
  restarted.request(60000, data);
  assert.equal(restarted.requests[2].headers['X-Tama-Power'], '1,77,1,1,3,1,2,159,1,1,8');
});

test('invalid samples do not block regular sync or leak into request headers', () => {
  const p = phone();
  p.ack();
  const words = [1, 0x50000000, 0x50008000, 0x50001065, 0x50a01000, 0x54001000,
    0x58001000, 0x66001000, 0x150001000, 0x50001000 + 0.1, '1342181376', null];
  const counts = [-1, 0.5, 65536, '42', null, undefined];
  for (const payload of [...words.map(RequestState => ({RequestState, Draws: 1})),
    ...counts.map(Draws => ({RequestState: 0x50001000, Draws}))]) {
    p.request(60000, payload);
    assert.deepEqual(p.requests.at(-1).headers, p.requests[0].headers);
  }
  assert.equal(p.requests.length, words.length + counts.length + 1);
});

test('rejecting the optional battery header still delivers the animation without a retry', () => {
  const p = phone(valid, true);
  p.ack();
  p.request(60000, {RequestState: 0x52321263, Draws: 60});
  assert.equal(p.requests.length, 2);
  assert.deepEqual(p.requests[1].headers, p.requests[0].headers);
  p.requests[1].respond({motion: image});
  assert.deepEqual(p.sent.at(-1), {MotionData: image});
});

test('legacy server sends only memory and attention flag', () => {
  const p = phone();
  p.ack();
  const memory = Array(464).fill(128);
  p.requests[0].respond({memory, showing_attention_icon: true, pc: 12, extra: 99});
  assert.deepEqual(p.sent[1], {STATEmemory: memory, STATEshowing_attention_icon: 1});
});

test('network failures and malformed data leave the last confirmed picture untouched', () => {
  const p = phone();
  p.ack();
  p.requests[0].ontimeout();
  p.requests[0].respond({motion: image});
  for (const bad of [null, 'not JSON', {motion: [1]}, {motion: [2, ...image]},
    {motion: [1, ...Array(448).fill(0)]}, {motion: [1, ...image, -1]}, {motion: [...image, 256]},
    {motion: [...image, 0.5]}, {memory: [null]}, {memory: Array(464).fill(0)}]) {
    p.request();
    p.requests.at(-1).respond(bad);
  }
  p.request();
  p.requests.at(-1).respond({motion: image}, 500);
  p.request();
  p.requests.at(-1).onerror();
  assert.equal(p.sent.length, 1);
  assert.equal(p.timers.length, 0);
  p.request();
  p.requests.at(-1).respond({motion: image});
  assert.deepEqual(p.sent.at(-1), {MotionData: image});
});

const syncStatus = p => p.config({type:'syncStatus'}).sync;

test('sync diagnostics distinguish a watch tick, a valid HTTP image and a delivery ACK', () => {
  const p = phone();
  p.ack(); // Settings alone are not a delivered image.
  const initial = syncStatus(p);
  assert.equal(initial.state, 'fetching');
  assert.deepEqual([initial.watchAt,initial.serverAt,initial.deliveredAt], [0,0,0]);
  assert.deepEqual(p.config({type:'load'}).sync, initial);
  p.requests[0].ontimeout();
  assert.equal(syncStatus(p).state, 'timeout');
  p.request();
  assert.equal(syncStatus(p).watchAt, 160000);
  p.advance(100);
  p.requests[1].respond({motion:image});
  assert.equal(syncStatus(p).state, 'queued');
  assert.equal(syncStatus(p).serverAt, 160100);
  assert.equal(syncStatus(p).deliveredAt, 0);
  p.advance(200);
  p.ack();
  const delivered = syncStatus(p);
  assert.equal(delivered.state, 'ok');
  assert.deepEqual([delivered.watchAt,delivered.serverAt,delivered.deliveredAt], [160000,160100,160300]);
  p.requests[0].respond('late response', 403);
  assert.deepEqual(syncStatus(p), delivered);
  assert.deepEqual(p.config({type:'load'}).sync, delivered);
  assert.equal(p.requests.length, 2);
  assert.equal(p.timers.length, 0);
});

test('manual sync shares the five-second guard and never reuses watch telemetry', () => {
  const p=phone();
  p.ack();
  p.requests[0].respond({motion:image});
  p.ack();
  p.request(60000, {RequestState:0x6d381054, Draws:7});
  assert.ok(p.requests[1].headers['X-Tama-Power']);
  p.requests[1].respond('denied: '+ID, 403);
  const denied=syncStatus(p);
  assert.equal(denied.state, 'http');
  assert.equal(denied.code, 403);
  assert.deepEqual([denied.watchAt,denied.serverAt,denied.deliveredAt],[160000,100000,100000]);
  assert.deepEqual(Object.keys(denied).sort(), ['code','deliveredAt','serverAt','state','watchAt']);
  p.advance(4999);
  assert.equal(p.config({type:'syncNow'}).ok, false);
  p.advance(1);
  const manual=p.config({type:'syncNow'});
  assert.equal(manual.ok, true);
  assert.equal(manual.sync.state, 'fetching');
  assert.equal(manual.sync.watchAt, denied.watchAt);
  assert.equal(p.config({type:'syncNow'}).ok, false);
  assert.equal(p.requests.length, 3);
  assert.equal(p.requests[2].url, URL_BASE+'/state');
  assert.equal(p.requests[2].method, 'GET');
  assert.deepEqual(p.requests[2].headers,p.requests[0].headers);
  p.requests[2].respond({motion:image});
  p.ack();
  assert.equal(syncStatus(p).state, 'ok');
  assert.doesNotMatch(JSON.stringify([denied,manual,p.logs,p.urls]), /my-private-watch-id|tama\.example|denied/);
  assert.equal(p.store.get('TAMATIME_LINK'), JSON.stringify(valid));
  assert.equal(p.timers.length, 0);
});

test('calendar-only ACK leaves the connection failure and last confirmed image times intact', () => {
  const start=localTime(10);
  const p=phone({...valid,Style:2,Agenda:true},false,'gabbro',start);
  p.ack();
  p.subscriptions[0].config.onData({instances:[meeting,lunch]});
  p.requests[0].respond({motion:image});
  p.ack();
  p.request();
  p.requests[1].onerror();
  assert.deepEqual(Object.keys(p.sent.at(-1)), ['AgendaData']);
  p.ack();
  const status=syncStatus(p);
  assert.equal(status.state,'network');
  assert.deepEqual([status.watchAt,status.serverAt,status.deliveredAt],[start+60000,start,start]);
  assert.doesNotMatch(JSON.stringify(status),/Riunione|Pranzo/);
  assert.equal(p.requests.length,2);
  assert.equal(p.timers.length,0);
});

test('missing callbacks surface on status read alone and a late ACK cannot mask a new failure', () => {
  const p=phone();
  p.ack();
  p.advance(5001);
  assert.equal(syncStatus(p).state,'timeout');
  p.requests[0].respond({motion:image});
  assert.equal(syncStatus(p).serverAt,0);
  p.request();
  p.requests[1].respond({motion:image});
  const [delayedAck]=p.pending.shift();
  p.advance(15001);
  assert.equal(syncStatus(p).state,'delivery');
  assert.equal(p.requests.length,2);
  assert.equal(p.timers.length,0);
  p.request();
  p.requests[2].respond('bad image');
  delayedAck();
  assert.equal(syncStatus(p).state,'invalid');
  assert.equal(syncStatus(p).deliveredAt,0);
});

test('a delivered but stale pet is distinct from a healthy sync or an undelivered image', () => {
  for (const [motionFlags,contextFlags] of [[2,0],[0,128]]) {
    const p=phone();
    p.ack();
    const motion=image.slice();
    motion[1]=motionFlags;
    const context=[1,3,2,3,14,contextFlags,0,255,255,255,255,0,0];
    p.requests[0].respond({motion,context});
    p.advance(200);
    p.ack();
    assert.equal(syncStatus(p).state,'stale');
    assert.equal(syncStatus(p).deliveredAt,100200);
    p.request();
    p.requests[1].respond({motion:image});
    p.ack();
    assert.equal(syncStatus(p).state,'ok');
  }
});

test('a fresh manual image survives the previous image exhausting Bluetooth retries', () => {
  const p=phone();
  p.ack();
  p.requests[0].respond({motion:image});
  p.advance(5500);
  assert.equal(p.config({type:'syncNow'}).ok,true);
  const fresh=[...image,12];
  p.requests[1].respond({motion:fresh});
  assert.equal(p.sent.length,2);
  for (let i=0;i<2;++i) { p.nack(); p.timers.shift()(); }
  p.nack();
  assert.deepEqual(p.sent.at(-1),{MotionData:fresh});
  assert.equal(syncStatus(p).state,'queued');
  p.ack();
  assert.equal(syncStatus(p).state,'ok');
  assert.equal(p.requests.length,2);
  assert.equal(p.timers.length,0);
});

test('failed delivery and link changes cannot reuse an old successful sync', () => {
  const p=phone();
  p.ack();
  p.requests[0].respond({motion:image});
  p.ack();
  p.request();
  p.requests[1].respond({motion:image});
  for (let i=0;i<2;++i) { p.nack(); p.timers.shift()(); }
  p.nack();
  assert.equal(syncStatus(p).state,'delivery');
  assert.equal(syncStatus(p).deliveredAt,100000);
  assert.equal(p.requests.length,2);
  p.request();
  p.save({PebbleID:'replacement'});
  p.requests[2].respond({motion:image});
  const reset=syncStatus(p);
  assert.equal(reset.state,'fetching');
  assert.deepEqual([reset.watchAt,reset.serverAt,reset.deliveredAt],[0,0,0]);
  p.save({APIServerUrl:'',PebbleID:''});
  assert.equal(p.config({type:'syncNow'}).ok,false);
  assert.equal(syncStatus(p).state,'idle');
  assert.equal(p.requests.length,4);
});

test('reject unsafe paths, wrong server settings, missing IDs and malformed saves', () => {
  for (const url of ['https://tama.example/pebble', 'https://tama.example/pebble/watchface',
    'https://tama.example', 'https://tama.example/state', 'https://tama.example/../watchface',
    'https://a@b/watchface', URL_BASE + '?x', URL_BASE + '#fragment', 'file:///watchface']) {
    assert.equal(phone({...valid, APIServerUrl: url}).requests.length, 0);
  }
  assert.equal(phone({...valid, PebbleID: 'abc\r\nx-bad:1'}).requests.length, 0);
  const p = phone();
  p.ack();
  p.emit('webviewclosed', {response: ''});
  p.emit('webviewclosed', {response: '%00'});
  p.emit('webviewclosed', {response: '{}'});
  p.save({APIServerUrl: 'https://other.example/watchface', PebbleID: ''});
  p.save({APIServerUrl: 'https://other.example/pebble'});
  assert.equal(p.requests.length, 1);
  assert.equal(p.sent.length, 1);
});

test('switches discard old HTTP callbacks, clear the view and serialize settings before data', () => {
  const p = phone();
  p.ack();
  p.save({APIServerUrl: 'http://192.168.1.100:3535/watchface', PebbleID: 'new-id'});
  assert.equal(p.requests[0].aborted, true);
  assert.deepEqual(p.sent.at(-1), {Configured: 0});
  assert.equal(p.requests[1].headers['x-pebble-id'], 'new-id');
  p.requests[0].respond({motion: [...image, 123]});
  p.requests[1].respond({motion: image});
  p.ack();
  assert.equal(p.sent.at(-1).Configured, 1);
  p.ack();
  assert.deepEqual(p.sent.at(-1), {MotionData: image});
  p.ack();
  p.save({APIServerUrl: '', PebbleID: ''});
  p.ack();
  p.request();
  assert.equal(p.sent.at(-1).Configured, 0);
  assert.equal(p.requests.length, 2);
  assert.equal(p.sent.length, 5);
});

test('Bluetooth retries are bounded, never retry HTTP and stop when settings change', () => {
  const p = phone();
  p.ack();
  p.requests[0].respond({motion: image});
  for (let i = 0; i < 2; i++) {
    p.nack();
    assert.equal(p.timers.length, 1);
    p.timers.shift()();
  }
  p.nack();
  assert.equal(p.timers.length, 0);
  assert.equal(p.sent.length, 4);
  assert.equal(p.requests.length, 1);
  p.request();
  p.requests[1].respond({motion: image});
  p.nack();
  p.save({APIServerUrl: '', PebbleID: ''});
  p.timers.shift()();
  assert.equal(p.sent.at(-1).Configured, 0);
  assert.equal(p.timers.length, 0);
});

test('after phone suspension the next tick supersedes missing Bluetooth and HTTP callbacks', () => {
  const p = phone();
  const [delayedAck] = p.pending.shift();
  p.request();
  assert.ok(p.requests[0].aborted);
  assert.equal(p.requests.length, 2);
  assert.equal(p.sent.length, 2);
  p.requests[0].respond({motion: [...image, 10]});
  p.requests[1].respond({motion: image});
  delayedAck();
  assert.equal(p.sent.length, 2);
  p.ack();
  assert.deepEqual(p.sent.at(-1), {MotionData: image});
});

test('v4 instant preferences and opt-in weather merge into the existing minute response', () => {
  const p = phone({...valid,Style:2, Weather:true, MotionMode:4, SecondLook:false});
  assert.equal(p.sent[0].Studio,6);
  assert.equal(p.sent[0].MotionMode,4);
  p.ack();
  p.request(60000,{RequestState:0x6d381054, Draws: 7});
  assert.equal(p.requests[1].headers['X-Tama-Power'], '2,84,0,0,4,0,1,56,1,2,7');
  const context = [1,2,4,5,21,0,0,255,255,50,0,255,255];
  p.requests[1].respond({motion:image,context});
  const data = p.sent.at(-1);
  assert.deepEqual(data.ContextData,context);
  assert.equal(data.WeatherData.length,6);
  assert.deepEqual(data.WeatherData.slice(0,5),[4,255,255,255,255]);
  p.ack();
  let reply;
  function msg(data) { p.emit('configmessage',{data,respond(out){reply=out;}});return reply; }
  const settings=msg({type:'load'});
  assert.equal(settings.hasId,true);
  assert.ok(!JSON.stringify(settings).includes(ID));
  assert.equal(settings.lcd.length,64);
  assert.equal(msg({...settings,type:'look',Style:1,SecondLook:true,MotionMode:2}).ok,true);
  assert.equal(p.sent.at(-1).Studio,1);
  assert.equal(p.requests.length,2);
  assert.equal(msg({type:'connect',APIServerUrl:'https://other.invalid/watchface',PebbleID:''}).ok,false);
  assert.equal(msg({type:'connect',APIServerUrl:URL_BASE,PebbleID:''}).ok,true);
  assert.equal(p.requests.length,2);
});

test('sitter care keeps only the standard shield context on all platforms', () => {
  const context = [1,3,4,5,21,4,0,255,255,50,0,255,255];
  const motion = [1,0,1,5,...image.slice(4)];
  const actions = ['meal','snack','game','clean','medicine','lights','discipline'];
  for (const model of ['emery','gabbro','flint','basalt','chalk','diorite','aplite']) {
    const p = phone({...valid, Dashboard:true},false,model);
    p.ack();
    for (const [i,action] of actions.entries()) {
      if (i) p.request();
      const sitterEvent = {action, at:0x19ffedcba01+i, ageSec:i ? 89 : 0};
      p.requests[i].respond({motion,context,sitterEvent});
      assert.deepEqual(p.sent[i+1], {MotionData:motion,
        ContextData:context});
      assert.deepEqual(JSON.parse(p.store.get('beeplet.context.v5')),
        {generation:0,at:100000+60000*i,bytes:context,profile:1});
      const view = p.config({type:'load'});
      assert.deepEqual(view.pet,{at:100000+60000*i,food:3,joy:4,asleep:false,need:0,call:false,sitter:true});
      assert.ok(!('sitterEvent' in view));
      p.ack();
    }
    assert.equal(p.requests.length,actions.length);
    assert.equal(p.sent.length,actions.length+1);
    assert.equal(p.timers.length,0);
    assert.deepEqual(p.logs,[]);
  }
});

test('unconfirmed care and invalid snapshots preserve the original payload', () => {
  const context = [1,3,4,5,21,4,0,255,255,50,0,5,0];
  const event = {action:'lights',at:0x100000000,ageSec:1};
  const p = phone();
  p.ack();
  function check(motion,base,sitterEvent,expected,active) {
    if (p.sent.length>1) p.request();
    p.requests.at(-1).respond({motion,context:base,sitterEvent});
    assert.deepEqual(p.sent.at(-1), expected ? {MotionData:motion,ContextData:expected} : {MotionData:motion});
    const view = p.config({type:'load'});
    if (active) {
      assert.equal(view.pet.sitter,true);
      assert.ok(!('ending' in view.pet));
    }
    else assert.ok(!view.pet || !('sitter' in view.pet));
    p.ack();
  }
  for (const invalid of [undefined,null,{},[],true,'meal',{action:'meal'},
    ...['', 'manual','Meal','__proto__','meal ',1,['meal']].map(action=>({...event,action})),
    ...[0,-1,null,1.1,'42',Number.MAX_SAFE_INTEGER+1].map(at=>({...event,at})),
    ...[-1,90,null,3.2,'1'].map(ageSec=>({...event,ageSec}))])
    check(image,context,invalid,context,true);
  for (const [i,x] of [[1,5],[2,255],[3,100],[4,101],[5,0],[5,12],[5,36],[5,68],[5,132],
    [6,8],[7,24],[8,60],[11,0],[12,6]]) {
    const bad=context.slice();
    bad[i]=x;
    check(image,bad,event,bad,false);
  }
  for (const bad of [undefined,context.slice(0,12),[...context,0],[2,...context.slice(1)]])
    check(image,bad,event,null,false);
  for (const flags of [2,4,8]) check([1,flags,...image.slice(2)],context,event,context,false);
  const sleeping = context.slice();
  sleeping[5] |= 1;
  check(image,sleeping,event,sleeping,true);
  assert.equal(p.timers.length,0);
  assert.equal(p.store.size,1);
});

test('queued images always ignore old sitter receipts without extra messages, fetches or timers', () => {
  const context = [1,4,3,2,12,4,0,255,255,255,255,10,0];
  const sitterEvent = {action:'game',at:0x100000001,ageSec:89};
  const slow = phone();
  slow.ack();
  slow.request(1100);
  slow.requests[0].respond({motion:image,context,sitterEvent});
  assert.equal(slow.requests.length,1);
  assert.deepEqual(slow.sent.at(-1),{MotionData:image,ContextData:context});
  for (const delayed of [false,true]) {
    const p = phone({...valid,Style:2, Weather:true,Dashboard:true});
    p.requests[0].respond({motion:image,context,sitterEvent});
    assert.equal(p.sent.length,1);
    if (delayed) p.request(1000);
    p.ack();
    const packet=p.sent.at(-1);
    assert.deepEqual(packet.ContextData,context);
    assert.equal(packet.WeatherData.length,6);
    assert.equal(p.timers.length,0);
    p.nack();
    assert.equal(p.timers.length,1);
    p.timers.shift()();
    assert.deepEqual(p.sent.at(-1),packet);
    p.nack();
    p.request(1000);
    p.timers.shift()();
    assert.deepEqual(p.sent.at(-1),{...packet,ContextData:context});
    p.ack();
    assert.equal(p.requests.length,1);
    assert.equal(p.sent.length,4);
    assert.equal(p.timers.length,0);
    assert.deepEqual(JSON.parse(p.store.get('beeplet.context.v5')).bytes,context);
  }
});

test('Living World keeps six weather bytes and only shows explicitly reported fog or storms', () => {
  const codes = ['unknown','sun','partly_cloudy','cloudy','light_rain','heavy_rain',
    'light_snow','heavy_snow','rain_and_snow'];
  const cases = [
    ...codes.map((code,i)=>[code,null,i]),
    ['heavy_rain','Temporali sparsi',9], ['light_rain','Temporale con pioggia',9],
    ['unknown','Thunderstorms',9], ['cloudy','Isolated Thunderstorms',9],
    ['heavy_rain','Rain with thunder',9], ['thunderstorm',null,9], ['t_storms',null,9],
    ['unknown','NEBBIA',10], ['cloudy','Banchi di nebbia',10], ['sun','Foggy',10],
    ['fog',null,10], ['freezing_fog',null,10], ['cloudy','Dense fog',10],
    ['heavy_rain','No thunderstorms',5], ['light_rain','Chance of thunderstorms',4],
    ['heavy_rain','Temporali possibili',5], ['unknown','Senza nebbia',0],
    ['unknown','Fog clearing tomorrow',0], ['cloudy','Rainstorm',3], ['heavy_rain','Storm surge',5],
    ['unknown','high humidity',0], ['cloudy','x'.repeat(500)+' fog',3], [null,{},0]
  ];
  for (const model of ['emery','gabbro']) {
    const p = phone({...valid,Style:2,Weather:true},false,model);
    p.ack();
    const sub = p.subscriptions[0].config;
    assert.equal(sub.category,'weather');
    assert.equal(sub.limit,1);
    assert.deepEqual([...sub.properties].sort(),['condition','condition_code','sunrise','sunset','temperature','wind_direction','wind_speed']);
    for (const [i,[code,text,expected]] of cases.entries()) {
      p.request();
      const before = p.sent.length;
      const properties = {
        condition_code:{[i%2 ? 'shortText':'longText']:{text:code}},
        condition:{[i%2 ? 'longText':'shortText']:{text}},
        humidity:{numericValue:{value:100}}
      };
      sub.onData({instances:[{properties},{properties:{condition_code:{shortText:{text:'fog'}}}}]});
      const view = p.config({type:'load'});
      assert.equal(view.Scene,0);
      assert.equal(view.WeatherCode,expected,code+' '+text);
      assert.equal(view.DetectedWeather,expected);
      assert.ok(view.MoonPhase>=0 && view.MoonPhase<=7);
      assert.equal(p.sent.length,before,'source callbacks and previews are local');
      p.requests.at(-1).respond({motion:image});
      assert.deepEqual(p.sent.at(-1),{MotionData:image,WeatherData:[expected,255,255,255,255,view.MoonPhase]});
      p.ack();
    }
    assert.equal(p.subscriptions.length,1);
    assert.equal(p.requests.length,cases.length+1);
    assert.equal(p.timers.length,0);
    assert.equal(p.store.size,1);
  }
});

test('only current wind at the first location changes the bits above the moon phase',()=>{
  const cases=[
    ['km/h',5.99,0],['km/h',6,1],['km/h',19.99,1],['km/h',20,2],['km/h',0,0],
    ['m/s',1.6,0],['m/s',1.7,1],['m/s',5.5,1],['m/s',5.6,2],
    ['mph',3.7,0],['mph',3.8,1],['mph',12.4,1],['mph',12.5,2],
    ['knots',3.2,0],['knots',3.3,1],['knots',10.7,1],['knots',10.8,2],
    [null,null,0],['km/h',-20,0],['km/h',Infinity,0],['km/h',NaN,0],
    ['km/h','42',0],['km/h',null,0],['km/h',[42],0],['unknown',42,0],[undefined,42,0]
  ];
  for (const model of ['emery','gabbro']) {
    const p=phone({...valid,Style:2,Weather:true},false,model);
    p.ack();
    const sub=p.subscriptions[0].config;
    for (const [i,[unit,value,level]] of cases.entries()) {
      if(i) p.request();
      const properties={condition_code:{shortText:{text:'sun'}}};
      if(unit!==null) properties.wind_speed={numericValue:{unit,value}};
      sub.onData({instances:[{properties},{properties:{wind_speed:{numericValue:{unit:'km/h',value:36}}}}]});
      assert.equal(p.requests.length,i+1);
      assert.equal(p.sent.length,i+1,'wind waits for the existing sync');
      p.requests[i].respond({motion:image});
      const moon=p.config({type:'load'}).MoonPhase;
      assert.ok(Number.isInteger(moon) && moon>=0 && moon<=7);
      assert.deepEqual(p.sent.at(-1),{MotionData:image,WeatherData:[1,255,255,255,255,moon|(level<<3)]},
        model+' '+value+' '+unit);
      p.ack();
    }
    assert.equal(p.subscriptions.length,1);
    assert.equal(p.timers.length,0);
  }
});

test('wind bearing packs eight sectors of origin and two speeds without extra traffic',()=>{
  const cases=[
    // At each sector centre, lighter wind uses the odd code and stronger wind the even one.
    ...[0,45,90,135,180,225,270,315].flatMap((degrees,i)=>[
      [6,degrees,undefined,3+2*i], [20,degrees,'°',4+2*i]
    ]),
    [6,22.499,'deg',3],[6,22.5,'degrees',5],[20,337.499,'Degree',18],
    [20,337.5,'DEG',4],[6,360,'°',3],[6,0,'',3],
    [5.99,90,'°',0],[0,270,undefined,0],[undefined,180,'deg',0],
    [6,-1,'°',1],[20,361,'°',2],[20,NaN,'°',2],[20,Infinity,'°',2],
    [6,null,'°',1],[6,'90','°',1],[20,1,'radians',2],[6,90,['deg'],1],
    [20,undefined,undefined,2]
  ];
  for (const model of ['emery','gabbro']) {
    const p=phone({...valid,Style:2,Weather:true},false,model);
    p.ack();
    const sub=p.subscriptions[0].config;
    for (const [i,[speed,bearing,unit,code]] of cases.entries()) {
      if(i) p.request();
      const properties={};
      if(speed!==undefined) properties.wind_speed={numericValue:{value:speed,unit:'km/h'}};
      if(bearing!==undefined) properties.wind_direction={numericValue:{value:bearing,unit}};
      sub.onData({instances:[{properties},{properties:{wind_direction:{numericValue:{value:90}}}}]});
      assert.equal(p.requests.length,i+1);
      assert.equal(p.sent.length,i+1);
      p.requests[i].respond({motion:image});
      const moon=p.config({type:'load'}).MoonPhase;
      assert.deepEqual(p.sent.at(-1),{MotionData:image,WeatherData:[0,255,255,255,255,moon|(code<<3)]},
        model+' '+speed+' km/h from '+bearing+' '+unit);
      p.ack();
    }
    assert.equal(p.subscriptions.length,1);
    assert.equal(p.timers.length,0);
  }
});

test('fixed scenes ride the preferences packet, never subscribe without opt-in and preserve queued images',()=>{
  const p = phone({...valid,Style:2,Weather:false});
  const initial=p.config({type:'load'});
  assert.equal(initial.Scene,0);
  assert.deepEqual([initial.WeatherCode,initial.DetectedWeather,initial.Sunrise,initial.Sunset],[0,0,65535,65535]);
  // Hold the initial settings ACK, then change the scene while an image is queued.
  p.requests[0].respond({motion:image});
  assert.ok(p.config({type:'look',Scene:9}).ok);
  assert.equal(p.sent.length,1);
  p.ack();
  const storm=[9,255,255,255,255,initial.MoonPhase];
  assert.deepEqual(p.sent.at(-1),{...p.sent[0],WeatherData:storm});
  p.ack();
  assert.deepEqual(p.sent.at(-1),{MotionData:image,WeatherData:storm});
  p.ack();
  for (let scene=10;scene>=0;scene--){
    const before=p.sent.length;
    assert.ok(p.config({type:'look',Scene:scene,WeatherCode:100,DetectedWeather:8,Sunrise:9}).ok);
    assert.equal(p.sent.length,before+1);
    assert.deepEqual(p.sent.at(-1),{...p.sent[0],WeatherData:[scene,255,255,255,255,initial.MoonPhase]});
    const view=p.config({type:'load'});
    assert.equal(view.WeatherCode,scene);
    assert.equal(view.DetectedWeather,0);
    p.ack();
  }
  assert.ok(p.config({type:'look',BatteryView:2}).ok);
  assert.ok(!('WeatherData' in p.sent.at(-1)));
  assert.equal(p.requests.length,1);
  assert.equal(p.timers.length,0);
  assert.equal(p.subscriptions.length,0);
  assert.ok(!JSON.stringify(p.sent).includes(ID));
  assert.ok(!JSON.stringify(p.sent).includes(URL_BASE));
});

test('forced scenes preserve solar times, clear stale readings and reject disabled subscription callbacks',()=>{
  const p=phone({...valid,Style:1,Weather:true,Scene:10},false,'gabbro');
  p.ack();
  assert.equal(p.subscriptions.length,0);
  p.config({type:'look',Style:2});
  assert.equal(p.sent.at(-1).WeatherData[0],10);
  p.ack();
  const sub=p.subscriptions[0].config;
  const localMinutes=sec=>new Date(sec*1000).getHours()*60+new Date(sec*1000).getMinutes();
  const rise=localMinutes(20400), set=localMinutes(68400);
  const times=[rise&255,rise>>8,set&255,set>>8];
  const event={instances:[{properties:{
    condition_code:{shortText:{text:'heavy_rain'}},
    wind_speed:{numericValue:{value:8,unit:'m/s'}},
    wind_direction:{numericValue:{value:270,unit:'°'}},
    sunrise:{timestamp:{value:20400}}, sunset:{timestamp:{value:68400}}
  }}],validUntilMs:159999};
  sub.onData(event);
  const view=p.config({type:'load'});
  assert.deepEqual([view.WeatherCode,view.DetectedWeather,view.Sunrise,view.Sunset],[10,5,rise,set]);
  p.requests[0].respond({motion:image});
  const windy=view.MoonPhase|(16<<3);
  assert.deepEqual(p.sent.at(-1).WeatherData,[10,...times,windy]);
  p.ack();
  p.config({type:'look',Scene:0});
  assert.deepEqual(p.sent.at(-1).WeatherData,[5,...times,windy]);
  p.ack();
  p.request();
  p.requests[1].respond({motion:image});
  const calm=[0,255,255,255,255,p.config({type:'load'}).MoonPhase];
  assert.deepEqual(p.sent.at(-1).WeatherData,calm);
  p.ack();
  delete event.validUntilMs;
  sub.onData(event);
  sub.onError({message:ID});
  assert.equal(p.config({type:'load'}).DetectedWeather,0);
  sub.onData(event);
  p.config({type:'look',Weather:false});
  assert.ok(p.subscriptions[0].stopped);
  assert.deepEqual(p.sent.at(-1).WeatherData,calm);
  p.ack();
  sub.onData(event);
  assert.equal(p.config({type:'load'}).DetectedWeather,0);
  p.config({type:'look',Scene:9});
  assert.deepEqual(p.sent.at(-1).WeatherData,[9,...calm.slice(1)]);
  p.ack();
  assert.equal(p.subscriptions.length,1);
  assert.equal(p.requests.length,2);
  assert.equal(p.timers.length,0);
  assert.deepEqual(p.logs,[]);
});

test('Scene validates live values, Clay strings, restarts and older settings forms',()=>{
  const p=phone({...valid,Style:2,Scene:9});
  p.emit('showConfiguration');
  for (const label of ['Scena','Automatica','Pioggia debole','Pioggia forte','Temporale','Nebbia']) assert.ok(p.urls[0].includes(label));
  p.ack();
  p.save({PebbleID:'',Scene:'10'});
  assert.equal(p.config({type:'load'}).Scene,10);
  p.ack();
  p.save({PebbleID:''});
  p.ack();
  const saved=JSON.parse(p.store.get('TAMATIME_LINK'));
  assert.equal(saved.Scene,10);
  const next=phone(saved,false,'gabbro');
  assert.equal(next.config({type:'load'}).Scene,10);
  for(const scene of [11,3.2,-1,'9','01',null,true,NaN,Infinity,['5'],{}]){
    p.config({type:'look',Scene:scene});
    assert.equal(p.config({type:'load'}).Scene,0);
    p.ack();
  }
  for(const scene of ['11','09','1e1',['9'],true]){
    p.save({PebbleID:'',Scene:scene});
    assert.equal(p.config({type:'load'}).Scene,0);
    p.ack();
  }
});

test('each dial preference occupies only its assigned bits and resets to zero', () => {
  const cases = [
    ['BatteryView', 0, 3, 0], ['DateView', 0, 7, 2], ['ClockFormat', 0, 2, 5],
    ['LeadingZero', true, false, 7], ['Accent', 0, 5, 8], ['InfoView', 0, 3, 11],
    ['PetVibration', true, false, 13], ['DateLanguage', 0, 1, 14],
    ['DisconnectView', 0, 2, 15], ['DisconnectVibe', false, true, 17],
    ['HourlyVibe', false, true, 18], ['QuietIcon', false, true, 19], ['LowPower', false, true, 20]
  ];
  for (const model of ['emery', 'gabbro']) {
    const p = phone(valid, false, model);
    const defaults = p.config({type:'load'});
    assert.equal(p.sent[0].DialPrefs, 0);
    p.ack();
    for (const [key, initial, last, shift] of cases) {
      assert.equal(defaults[key], initial, key);
      const values = typeof last === 'boolean' ? [last] : Array.from({length:last}, (_,i)=>i+1);
      for (const value of [...values, initial]) {
        assert.equal(p.config({type:'look', [key]:value}).ok, true);
        const bits = typeof value === 'boolean' ? +(value !== initial) : value;
        assert.equal(p.sent.at(-1).DialPrefs, bits << shift, key);
        assert.equal(p.config({type:'load'})[key], value);
        p.ack();
      }
    }
    assert.equal(p.requests.length, 1);
    assert.equal(p.timers.length, 0);
  }
});

test('legacy Clay, live settings and restarts preserve preferences and never change credentials through display edits', () => {
  const p = phone({...valid, Style:2, PowerHistory:false, MotionMode:4});
  p.ack();
  p.emit('showConfiguration');
  for (const phrase of ['Solo icona', 'Solo percentuale', 'Nascosta', 'SAB 26/12', '24 ore', 'Lilla',
    'Vibra a ogni ora', 'Aspetto e avvisi']) assert.ok(p.urls[0].includes(phrase), phrase);
  assert.ok(!p.urls[0].includes(ID));
  const prefs = {BatteryView:3, DateView:6, ClockFormat:1, LeadingZero:false, Accent:4, InfoView:2,
    PetVibration:false, DateLanguage:1, DisconnectView:2, DisconnectVibe:true, HourlyVibe:true,
    QuietIcon:true, LowPower:true};
  const expected = 3 | (6<<2) | (1<<5) | (1<<7) | (4<<8) | (2<<11) | (1<<13) |
    (1<<14) | (2<<15) | (1<<17) | (1<<18) | (1<<19) | (1<<20);
  assert.equal(p.config({type:'look', ...prefs, APIServerUrl:'https://other.invalid/watchface',
    PebbleID:'replacement-id', DialPrefs:-1}).ok, true);
  assert.deepEqual(p.sent.at(-1), {JSReady:1, Configured:1, MotionMode:4, UseSeconds:0,
    SwapScreens:0, Studio:2, DialPrefs:expected});
  p.ack();
  const view = p.config({type:'load'});
  assert.equal(view.PowerHistory, false);
  assert.equal(view.hasId, true);
  assert.equal(view.APIServerUrl, URL_BASE);
  assert.ok(!JSON.stringify(view).includes(ID));
  for (const [k,v] of Object.entries(prefs)) assert.equal(view[k], v);
  p.save({PebbleID:'', BatteryView:'1', DateView:'7', LeadingZero:true, Accent:'5', MotionMode:'4'});
  const changed = (expected & ~(3 | 28 | 128 | (7<<8))) | 1 | (7<<2) | (5<<8);
  assert.equal(p.sent.at(-1).DialPrefs, changed);
  p.ack();
  p.save({PebbleID:'', MotionMode:'4'});
  assert.equal(p.sent.at(-1).DialPrefs, changed);
  p.ack();
  assert.equal(p.config({type:'connect', APIServerUrl:URL_BASE, PebbleID:''}).ok, true);
  assert.equal(p.sent.at(-1).DialPrefs, changed);
  assert.equal(p.requests.length, 1);
  assert.equal(p.timers.length, 0);
  const saved = JSON.parse(p.store.get('TAMATIME_LINK'));
  assert.equal(saved.PebbleID, ID);
  assert.equal(saved.PowerHistory, false);
  const restarted = phone(saved, false, 'gabbro');
  assert.equal(restarted.sent[0].DialPrefs, changed);
  assert.equal(restarted.requests[0].headers['x-pebble-id'], ID);
  assert.ok(!JSON.stringify(restarted.sent).includes(ID));
});

test('invalid dial fields cannot spill into adjacent options or enable extra vibrations', () => {
  const huge = '7'.repeat(100000);
  const invalid = {BatteryView:-1, DateView:8, ClockFormat:3, Accent:6, InfoView:4, DateLanguage:2, DisconnectView:3,
    LeadingZero:'false', PetVibration:0, LowPower:1, DisconnectVibe:'true', HourlyVibe:{}, QuietIcon:[true]};
  const p = phone({...valid, ...invalid, DialPrefs:0xffffffff});
  assert.equal(p.sent[0].DialPrefs, 0);
  p.ack();
  for (const v of [huge, 2**40+1, 1.5, '2', '1e0', NaN, Infinity, null, true, [1], {}]) {
    assert.equal(p.config({type:'look', ...invalid, BatteryView:v, DateView:v, Accent:v}).ok,true);
    assert.equal(p.sent.at(-1).DialPrefs, 0);
    p.ack();
  }
  p.save({...invalid, BatteryView:'01', Accent:huge, DateView:['1']});
  assert.equal(p.sent.at(-1).DialPrefs, 0);
  assert.equal(p.requests.length, 1);
  assert.equal(p.timers.length, 0);
});

test('all five smaller platforms share time, date and battery controls without erasing modern options', () => {
  const hidden = {Style:2, SecondLook:false, Weather:true, Scene:9, Accent:4, InfoView:2,
    DisconnectView:1, QuietIcon:true, PetVibration:false, DisconnectVibe:true, HourlyVibe:true};
  const defaults = {BatteryView:0, DateView:0, ClockFormat:0, LeadingZero:true, DateLanguage:0, LowPower:false};
  const prefs = {BatteryView:3, DateView:7, ClockFormat:2, LeadingZero:false, DateLanguage:1, LowPower:true};
  const bits = 3 | (7<<2) | (2<<5) | (1<<7) | (1<<14) | (1<<20);
  const hiddenBits = (4<<8) | (2<<11) | (1<<13) | (1<<15) | (1<<17) | (1<<18) | (1<<19);
  for (const model of ['aplite', 'basalt', 'chalk', 'diorite', 'flint']) {
    const p = phone({...valid, ...hidden}, false, model);
    assert.equal(p.sent[0].DialPrefs, 0, model);
    p.ack();
    const view = p.config({type:'load'});
    for (const [k,v] of Object.entries(defaults)) assert.equal(view[k], v, k);
    for (const k of Object.keys(hidden)) assert.ok(!(k in view), k);
    for (const k of ['WeatherCode','DetectedWeather','Sunrise','Sunset','MoonPhase']) assert.ok(!(k in view), k);
    assert.equal(p.subscriptions.length,0);
    p.emit('showConfiguration');
    const html = p.urls[0];
    for (const label of ['Solo icona', 'Solo percentuale', 'Nascosta', 'SAB 26/12', '24 ore',
      'Zero iniziale', 'Lingua della data', 'Nascondi i secondi']) assert.ok(html.includes(label), label);
    for (const label of ['Living World', 'Secondo sguardo', 'Meteo Pebble', 'Temporale', 'Nebbia', 'Lilla', 'Vibra a ogni ora', ID])
      assert.ok(!html.includes(label), label);
    assert.equal(html.includes('Alla luce'), model === 'flint');
    const excluded = {Style:0, SecondLook:true, Weather:false, Scene:3, Accent:0, DisconnectVibe:false};
    assert.ok(p.config({type:'look', ...prefs, ...excluded, MotionMode:1}).ok);
    assert.equal(p.sent.at(-1).DialPrefs, bits);
    assert.equal(p.sent.at(-1).MotionMode, 1);
    p.ack();
    const changed = p.config({type:'load'});
    for (const [k,v] of Object.entries(prefs)) assert.equal(changed[k], v, k);
    p.save({PebbleID:'', BatteryView:'1', ClockFormat:'1', DateView:'6', ...excluded});
    const edited = 1 | (6<<2) | (1<<5) | (1<<7) | (1<<14) | (1<<20);
    assert.equal(p.sent.at(-1).DialPrefs, edited);
    p.ack();
    const saved = JSON.parse(p.store.get('TAMATIME_LINK'));
    assert.equal(phone(saved, false, model).sent[0].DialPrefs, edited);
    const next = phone(saved, false, 'gabbro');
    assert.equal(next.sent[0].DialPrefs, edited | hiddenBits);
    const restored = next.config({type:'load'});
    for (const [k,v] of Object.entries(hidden)) assert.equal(restored[k], v, k);
    assert.equal(saved.PebbleID, ID);
    p.config({type:'look', ...defaults});
    assert.equal(p.sent.at(-1).DialPrefs, 0);
    p.ack();
    p.requests[0].respond({motion:image});
    assert.deepEqual(p.sent.at(-1), {MotionData:image});
    assert.equal(p.requests.length, 1);
    assert.equal(p.timers.length, 0);
  }
});

test('Dashboard toggle is local, clears private readings, and resets on an account change',()=>{
  const p=phone();
  p.ack();
  assert.equal(p.config({type:'load'}).Dashboard,false);
  const old=JSON.parse(p.store.get('TAMATIME_LINK'));
  assert.equal(p.config({type:'look',Dashboard:true,ConnectionEpoch:123}).refresh,true);
  assert.equal(p.config({type:'load'}).Dashboard,true);
  assert.equal(p.sent.length,1);
  assert.equal(p.requests.length,1);
  const context=[1,1,3,3,12,16,3,255,255,45,0,255,255];
  p.requests[0].respond({motion:image,context});
  p.ack();
  const compact=JSON.parse(p.store.get('beeplet.context.v5'));
  assert.deepEqual(compact.bytes,context);
  assert.equal(compact.generation,0);
  assert.ok(!JSON.stringify(compact).includes(old.PebbleID));
  p.store.set('beeplet.readings.v5','SAMPLE');
  assert.equal(p.config({type:'look',Dashboard:false}).refresh,true);
  assert.ok(!p.store.has('beeplet.context.v5') && !p.store.has('beeplet.readings.v5'));
  assert.equal(p.requests.length,1);
  assert.equal(p.sent.length,2);
  p.config({type:'look',Dashboard:true});
  p.request();
  const next=p.config({type:'connect',APIServerUrl:URL_BASE,PebbleID:'replacement'});
  assert.equal(next.refresh,true);
  assert.equal(next.Dashboard,false);
  assert.equal(p.requests.length,3);
  assert.ok(p.requests[1].aborted);
  assert.ok(JSON.parse(p.store.get('TAMATIME_LINK')).ConnectionEpoch>0);
  p.requests[1].respond({motion:image,context});
  assert.ok(!p.store.has('beeplet.context.v5'));
  assert.equal(p.requests[2].headers['x-pebble-id'],'replacement');
});

// Same documented source shapes as the built-in pypkjs Calendar plugin.
const localTime=(h,m=0)=>+new Date(2026,2,16,h,m);
function appointment(name,start,end,props={}) {
  return {properties:{name:{longText:{text:name}},calendar:{shortText:{text:'Casa'}},
    starts_at:{timestamp:{value:start/1000}},ends_at:{timestamp:{value:end/1000}},
    all_day:{boolean:{value:false}},...props}};
}
function titles(bytes) {
  const values=[];
  let i=6;
  for(let n=0;n<bytes[5];n++){
    const len=bytes[i+4]&63;
    values.push(Buffer.from(bytes.slice(i+6,i+6+len)).toString());
    i+=6+len;
  }
  assert.equal(bytes.length,i);
  return values;
}
const meeting=appointment('Riunione team',localTime(10),localTime(10,30));
const lunch=appointment('Pranzo con Luca',localTime(13),localTime(13,45));
const training=appointment('Pilates',localTime(18,30),localTime(19,30));

test('Oggi uses one calendar subscription, same minute sync, three local rows and short cache confirmation',()=>{
  for (const model of ['emery','gabbro']) {
    const p=phone({...valid,Style:2,Agenda:true,Weather:true,Dashboard:true},false,model,localTime(9,59));
    const [weather,calendar]=p.subscriptions.map(s=>s.config);
    assert.equal(calendar.category,'calendar');
    assert.equal(calendar.item,'event');
    assert.deepEqual([...calendar.properties],['starts_at','ends_at','all_day','name','calendar']);
    calendar.onData({instances:[training,lunch,meeting]});
    weather.onData({instances:[{properties:{temperature:{numericValue:{unit:'°C',value:-7.4}}}}]});
    assert.equal(p.config({type:'load'}).NextTime,'10:00');
    assert.equal(p.sent.length,1);
    p.ack();
    const motion=image.concat(new Array(378).fill(0));
    const context=[1,3,2,3,22,4,0,255,255,255,255,60,0];
    p.requests[0].respond({motion,context});
    const packet=p.sent.at(-1), a=packet.AgendaData;
    assert.deepEqual(a.slice(0,6),[1,125,26,3,16,3]);
    assert.deepEqual(titles(a),['Riunione team','Pranzo con Luca','Pilates']);
    assert.equal(packet.WeatherData[6],93);
    assert.equal(packet.MotionData.length,448);
    assert.ok(1+Object.values(packet).reduce((n,b)=>n+b.length+7,0)<=768);
    p.ack();
    p.request(60000,{RequestState:1,AgendaData:1});
    p.requests[1].respond({motion,context});
    assert.deepEqual(p.sent.at(-1).AgendaData,[2,125]);
    assert.equal(p.config({type:'load'}).NextTime,'13:00');
    p.ack();
    p.request();
    p.requests[2].respond({motion,context});
    assert.equal(p.sent.at(-1).AgendaData[0],1,'watch lost its cache');
    p.ack();
    assert.equal(p.requests.length,3);
    assert.equal(p.sent.length,4);
    assert.equal(p.timers.length,0);
    assert.doesNotMatch(JSON.stringify([[...p.store],p.logs,p.requests,p.urls]),/Riunione|Pilates|Pranzo/);
    assert.equal(p.config({type:'look',HideTitles:true}).ok,true);
    assert.equal(p.subscriptions[1].stopped,true);
    assert.deepEqual(p.sent.at(-1).AgendaData,[0]);
    p.ack();
    const privacy=p.subscriptions[2].config;
    assert.deepEqual([...privacy.properties],['starts_at','ends_at','all_day']);
    privacy.onData({instances:[meeting,lunch]});
    calendar.onData({instances:[training]});
    assert.equal(p.config({type:'load'}).NextTitle,'Impegno privato');
    p.request();
    p.requests[3].respond({motion,context});
    assert.deepEqual(titles(p.sent.at(-1).AgendaData),['Impegno privato','Impegno privato']);
    p.nack();
    privacy.onError({code:'denied'});
    p.timers.shift()();
    assert.deepEqual(p.sent.at(-1).AgendaData,[0]);
    assert.equal(p.config({type:'load'}).AgendaStatus,'error');
    p.ack();
    p.config({type:'look',Agenda:false});
    assert.deepEqual(p.sent.at(-1).AgendaData,[0]);
    assert.equal(p.subscriptions[2].stopped,true);
    assert.equal(p.requests.length,4);
  }
});

test('Oggi can resume an overlapping event locally without dropping the next start or leaking its title',()=>{
  const end=localTime(10,15);
  const brief=appointment('Breve',localTime(10),end);
  const earlier=appointment('Riservato',localTime(9),localTime(11),{private:{boolean:{value:true}}});
  const other=appointment('Altro',localTime(13),localTime(14));
  for (const hidden of [false,true]) {
    const p=phone({...valid,Agenda:true,HideTitles:hidden},false,'emery',end-5000);
    p.ack();
    p.subscriptions[0].config.onData({instances:[brief,lunch,other,earlier,training]});
    const preview=p.config({type:'load'});
    assert.equal(preview.NextTime,'13:00');
    assert.equal(preview.NextTitle,hidden?'Impegno privato':'Pranzo con Luca');
    p.requests[0].respond({motion:image});
    const a=p.sent.at(-1).AgendaData;
    assert.deepEqual(titles(a),hidden?Array(3).fill('Impegno privato'):['Breve','Pranzo con Luca','Impegno privato']);
    const second=12+(a[10]&63), third=second+6+(a[second+4]&63);
    assert.equal(a[second+5],1,'simultaneous start still counted');
    assert.deepEqual(a.slice(third,third+4),[28,2,148,2]); // 09:00 to 11:00
    assert.equal(a[third+4]>>6,3);
    assert.equal(a[third+5],0);
    assert.equal(p.requests.length,1);
    assert.equal(p.timers.length,0);
    assert.doesNotMatch(JSON.stringify([[...p.store],p.logs,p.requests,p.urls,preview]),/Riservato/);
  }
});

test('Oggi preview keeps the current event when the only other row is a recovery candidate',()=>{
  const end=localTime(10,15);
  const p=phone({...valid,Agenda:true},false,'gabbro',end-65000);
  p.ack();
  p.subscriptions[0].config.onData({instances:[
    appointment('Passato',localTime(-1),localTime(14)),
    appointment('Lungo',localTime(8),localTime(12)),
    appointment('Laboratorio',localTime(9),localTime(11)),
    appointment('Breve',localTime(10),end),
    appointment('Finisce insieme',localTime(9,30),end)
  ]});
  p.requests[0].respond({motion:image});
  assert.deepEqual(titles(p.sent.at(-1).AgendaData),['Breve','Laboratorio']);
  const preview=p.config({type:'load'});
  assert.equal(preview.NextTime,'Ora');
  assert.equal(preview.NextTitle,'Breve');
  p.ack();
  p.request(60000,{RequestState:1,AgendaData:1});
  p.requests[1].respond({motion:image});
  assert.deepEqual(p.sent.at(-1).AgendaData,[2,125]);
  p.ack();
  p.request();
  assert.equal(p.config({type:'load'}).NextTitle,'Laboratorio');
  p.requests[2].respond({motion:image});
  assert.deepEqual(titles(p.sent.at(-1).AgendaData),['Laboratorio']);
});

test('Oggi keeps the second future event when the earlier one cannot resume within the TTL',()=>{
  const end=localTime(10,15);
  const brief=appointment('Breve',localTime(10),end);
  const earlier=appointment('Lungo',localTime(9),localTime(11));
  for (const [at,expiry,next] of [
    [end-125000,null,lunch],
    [end-60000,end,lunch],
    [end-60000,null,appointment('Inizia subito',end,localTime(11))]
  ]) {
    const p=phone({...valid,Agenda:true},false,'emery',at);
    p.ack();
    p.subscriptions[0].config.onData({instances:[brief,next,earlier,training],validUntilMs:expiry});
    p.requests[0].respond({motion:image});
    assert.deepEqual(titles(p.sent.at(-1).AgendaData),['Breve',next.properties.name.longText.text,'Pilates']);
  }
});

test('Calendar ignores all-day events, invalid rows, other dates, cancelled and declined signals',()=>{
  const p=phone({...valid,Agenda:true},false,'gabbro',localTime(10,1));
  p.ack();
  const api=p.subscriptions[0].config;
  const yes={boolean:{value:true}};
  const long='Caffè e tè    '+('è'.repeat(35));
  const items=[{},null,meeting,appointment('all',localTime(11),localTime(12),{all_day:yes}),
    appointment('reject',localTime(11),localTime(12),{declined:yes}),
    appointment('yesterday',localTime(-1),localTime(11)),
    appointment('bad',localTime(11),localTime(11)),appointment('cancel',localTime(11),localTime(12),{cancelled:yes}),
    appointment('domani',localTime(25),localTime(26)),appointment(long,localTime(12),localTime(14)),
    appointment('Secret',localTime(12),localTime(13),{private:yes})];
  api.onData({instances:items,validUntilMs:localTime(10,2)});
  p.requests[0].respond({motion:image});
  const a=p.sent.at(-1).AgendaData,t=titles(a);
  assert.equal(a[1],60);
  assert.equal(a[6+6+13+5],1);
  assert.equal(t[0],'Riunione team');
  assert.match(t[1],/^Caffè e tè è+/);
  assert.doesNotMatch(t[1],/�/);
  assert.equal(t[2],'Impegno privato');
  p.ack();
  p.request();
  p.requests[1].respond({motion:image});
  assert.deepEqual(p.sent.at(-1).AgendaData,[0]);
  p.ack();
  api.onData({instances:[meeting]});
  assert.equal(p.config({type:'load'}).NextTime,'Ora');
  api.onData({instances:[]});
  assert.equal(p.config({type:'load'}).AgendaStatus,'empty');
  api.onData({instances:[lunch]});
  p.request();
  p.requests.at(-1).respond({},503);
  assert.deepEqual(Object.keys(p.sent.at(-1)),['AgendaData']);
  assert.deepEqual(titles(p.sent.at(-1).AgendaData),['Pranzo con Luca']);
  assert.equal(p.timers.length,0);
});

test('Calendar is opt-in and absent on Originale and compact models, temperature uses existing source',()=>{
  for(const [model,style] of [['emery',0],['gabbro',0],['aplite',1],['basalt',1],['flint',2],['chalk',2],['diorite',1]]){
    const p=phone({...valid,Style:style,Agenda:true},false,model);
    assert.equal(p.subscriptions.length,0);
    assert.ok(!('AgendaData' in p.sent[0]));
  }
  const p=phone({...valid,Style:2,Weather:true});
  assert.equal(p.subscriptions.length,1);
  const meteo=p.subscriptions[0].config;
  p.ack();
  for(const [n,[value,unit,expected]] of [[0,'°C',100],[101,'°F',201],[24,'',null],[24,'°K',null],[null,'°C',null],[89,'°C',null]].entries()){
    if(n) p.request();
    meteo.onData({instances:[{properties:{temperature:{numericValue:{value,unit}}}}]});
    p.requests.at(-1).respond({motion:image});
    assert.equal(p.sent.at(-1).WeatherData[6]??null,expected);
    p.ack();
  }
  p.config({type:'look',Temperature:false});
  assert.equal(p.sent.at(-1).WeatherData.length,6);
  assert.equal(p.timers.length,0);
});

test('Oggi preserves 63-byte titles, marks longer ones and masks all three without leaking a name',()=>{
  const names=['A'.repeat(60)+'€','B'.repeat(61)+'è','C'.repeat(64)];
  const entries=names.map((name,i)=>appointment(name,localTime(10+i),localTime(10+i,30)));
  const motion=image.concat(new Array(378).fill(0));
  const context=[1,3,2,3,22,4,0,255,255,255,255,60,0];
  for (const model of ['emery','gabbro']) {
    const p=phone({...valid,Style:2,Agenda:true,Weather:true},false,model,localTime(10,1));
    const [weather,calendar]=p.subscriptions.map(s=>s.config);
    weather.onData({instances:[{properties:{temperature:{numericValue:{unit:'°C',value:16}}}}]});
    calendar.onData({instances:entries});
    p.ack();
    p.requests[0].respond({motion,context});
    const packet=p.sent.at(-1), a=packet.AgendaData;
    assert.equal(a.length,213);
    assert.deepEqual(titles(a),[names[0],names[1],'C'.repeat(60)+'...']);
    const size=1+Object.values(packet).reduce((n,b)=>n+b.length+7,0);
    assert.equal(size,710);
    assert.ok(size<=768);
    p.ack();
    p.request(60000,{RequestState:1,AgendaData:1});
    p.requests[1].respond({motion,context});
    assert.deepEqual(p.sent.at(-1).AgendaData,[2,125]);
    p.ack();
    // A changed suffix beyond the old 33-byte cutoff must invalidate the cache.
    const extra=['D'.repeat(59)+'€è','E'.repeat(59)+'è€','F'.repeat(60)+'èè'];
    calendar.onData({instances:extra.map((s,i)=>appointment(s,localTime(10+i),localTime(10+i,30)))});
    p.request(60000,{RequestState:1,AgendaData:1});
    p.requests[2].respond({motion,context});
    assert.deepEqual(titles(p.sent.at(-1).AgendaData),['D'.repeat(59)+'...','E'.repeat(59)+'...','F'.repeat(60)+'...']);
    p.ack();
    p.config({type:'look',HideTitles:true});
    assert.deepEqual(p.sent.at(-1).AgendaData,[0]);
    p.ack();
    p.subscriptions.at(-1).config.onData({instances:entries});
    p.request(60000,{RequestState:1,AgendaData:1});
    p.requests[3].respond({motion,context});
    assert.deepEqual(titles(p.sent.at(-1).AgendaData),Array(3).fill('Impegno privato'));
    assert.equal(p.config({type:'load'}).NextTitle,'Impegno privato');
    assert.doesNotMatch(JSON.stringify([[...p.store],p.logs,p.requests,p.urls,p.config({type:'load'})]),/([A-F])\1{40}/);
    assert.equal(p.timers.length,0);
  }
});

test('a milestone shares the minute response and is sent only once after the watch ACK', () => {
  const p = phone({...valid, Style:2, Weather:true, Agenda:true}, false, 'emery', localTime(10,1));
  p.ack();
  p.subscriptions[1].config.onData({instances:[meeting,lunch,training].map((e,i)=>
    ({properties:{...e.properties,name:{longText:{text:'A'.repeat(60)+i}}}}))});
  const motion = [1,0,1,3,...Array(444).fill(0)];
  const replay = [1,1,0,0,0,4,0,4,1,0,128,...Array(389).fill(0)];
  const context = [1,3,2,3,14,0,0,255,255,255,255,0,0];
  p.requests[0].respond({motion,replay,context});
  const first = p.sent.at(-1);
  assert.deepEqual(first.ReplayData,replay);
  assert.equal(first.MotionData.length,70);
  assert.equal(first.AgendaData[5],3);
  assert.ok(1+Object.values(first).reduce((n,v)=>n+7+v.length,0)<=768);
  p.ack();
  p.request();
  p.requests[1].respond({motion,replay,context});
  assert.equal(p.sent.at(-1).ReplayData,undefined);
  assert.deepEqual(p.sent.at(-1).MotionData,motion);
  assert.equal(p.requests.length,2);
});
