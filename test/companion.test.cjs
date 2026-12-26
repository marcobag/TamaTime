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

// Exercise the same Clay package loaded by the SDK. No live Pebble or server.
function phone(saved = valid) {
  const handlers = {}, sent = [], pending = [], requests = [], timers = [], logs = [], urls = [];
  const store = new Map([['TAMATIME_LINK', JSON.stringify(saved)]]);
  const keys = { RequestState: 101 };
  let now = 100000;
  function emit(name, event) {
    for (const fn of handlers[name] || []) fn(event);
  }
  class Xhr {
    constructor() { this.headers = {}; }
    open(method, url) { this.method = method; this.url = url; }
    setRequestHeader(k, v) { this.headers[k] = v; }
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
    localStorage: { getItem: k => store.get(k) || null, setItem: (k, v) => store.set(k, v) },
    setTimeout(fn) { timers.push(fn); },
    Date: class extends Date { static now() { return now; } },
    Pebble: {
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
  modules['@rebble/clay'] = load('node_modules/@rebble/clay/src/js/index.js');
  modules['./config'] = load('src/pkjs/config.js');
  load('src/pkjs/index.js');
  emit('ready');
  return {
    sent, requests, timers, logs, urls, emit, pending, store,
    ack() { pending.shift()[0](); },
    nack() { pending.shift()[1](); },
    request(time = 60000, key = 'RequestState') {
      now += time;
      emit('appmessage', { payload: { [key]: 1 } });
    },
    save(values, encode = true) {
      const fields = Object.entries({...valid, ...values}).map(([k, value]) => [k, {value}]);
      const raw = JSON.stringify(Object.fromEntries(fields));
      emit('webviewclosed', {response: encode ? encodeURIComponent(raw) : raw});
    }
  };
}

test('new install starts in wrist mode, no request before setup, all three Clay choices persist', () => {
  const p = phone(null);
  assert.deepEqual(p.sent, [{JSReady: 1, Configured: 0, MotionMode: 0, UseSeconds: 0, SwapScreens: 0}]);
  p.ack();
  p.request();
  assert.equal(p.requests.length, 0);
  p.save({APIServerUrl: URL_BASE + '/', MotionMode: '1', UseSeconds: true, SwapScreens: true});
  assert.deepEqual(p.sent.at(-1), {JSReady: 1, Configured: 1, MotionMode: 1, UseSeconds: 1, SwapScreens: 1});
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
  for (const label of ['Al gesto del polso', 'Sempre in movimento', 'Statico', 'ID salvato']) {
    assert.ok(html.includes(label));
  }
  for (const secret of [ID, 'private-account-token', 'private-watch-token']) {
    assert.ok(!html.includes(secret));
  }
});

test('one read-only fetch at startup, no overlapping fetch or watch transfer, no secrets', () => {
  const p = phone();
  const first = p.requests[0];
  assert.equal(first.method, 'GET');
  assert.equal(first.url, URL_BASE + '/state');
  assert.deepEqual(first.headers, {'x-pebble-id': ID, 'X-Tama-Motion': '1'});
  assert.equal(first.timeout, 5000);
  p.request(100);
  first.respond({motion: image, memory: [123], personal: 'private-state'});
  assert.equal(p.sent.length, 1);
  p.ack();
  assert.deepEqual(p.sent[1], {MotionData: image});
  p.ack();
  p.request(50);
  assert.equal(p.requests.length, 1);
  p.request(60000, 101);
  assert.equal(p.requests.length, 2);
  assert.equal(p.timers.length, 0);
  for (const secret of [URL_BASE, ID, 'private-state']) assert.ok(!JSON.stringify(p.sent).includes(secret));
  assert.deepEqual(p.logs, []);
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
