'use strict';

const test = require('node:test');
const assert = require('node:assert/strict');
const fs = require('node:fs');
const path = require('node:path');
const vm = require('node:vm');

const ROOT = path.join(__dirname, '../TamaCare');
const bundle = process.env.CARE_PBW_PATH && require('node:child_process').execFileSync('unzip',
  ['-p', path.resolve(process.env.CARE_PBW_PATH), 'pebble-js-app.js'], {encoding: 'utf8'});
const valid = { APIServerUrl: 'https://tama.example/tama-link/watchface', PebbleID: 'private-test-id' };
const revision = 'a'.repeat(32);
const status = {revision, available: ['meal', 'game', 'clean', 'medicine', 'sitter'],
  active: null, last: null, food: 1, happiness: 3, name: 'Kiko', reason: null};
const done = (action, result = 'done') => ({...status, last: {action, result, at: 100000}, accepted: true});

function phone(saved = valid, launcher) {
  const handlers = {}, sent = [], requests = [], timers = [], urls = [], launched = [];
  const store = new Map([['TAMACARE_LINK', JSON.stringify(saved)]]);
  const modules = { message_keys: { Action: 10000, Ticket: 10001 } };
  let now = 100000, failRadio = false;
  function emit(name, event) {
    for (const fn of handlers[name] || []) fn(event);
  }
  class Xhr {
    constructor() { this.headers = {}; }
    open(method, url) { this.method = method; this.url = url; }
    setRequestHeader(k, v) { this.headers[k] = v; }
    send(body) { this.body = body; requests.push(this); }
    abort() { this.aborted = true; this.onabort(); }
    respond(data, statusCode = 200) {
      this.status = statusCode;
      this.responseText = typeof data === 'string' ? data : JSON.stringify(data);
      this.onload();
    }
  }
  const ctx = vm.createContext({
    require(name) { assert.ok(modules[name], name); return modules[name]; },
    XMLHttpRequest: Xhr,
    localStorage: { getItem: k => store.get(k) || null, setItem: (k, v) => store.set(k, v) },
    setTimeout(fn, ms) { const t = {fn, ms}; timers.push(t); return t; },
    clearTimeout(t) { if (timers.includes(t)) timers.splice(timers.indexOf(t), 1); },
    Date: class extends Date { static now() { return now; } },
    Pebble: {
      addEventListener(name, fn) { (handlers[name] ||= []).push(fn); },
      sendAppMessage(packet, ack, nack) { sent.push(structuredClone(packet)); (failRadio ? nack : ack)(); },
      getAccountToken: () => 'private-account-token',
      getWatchToken: () => 'private-watch-token',
      openURL(url) { urls.push(decodeURIComponent(url)); },
      invokeAction: launcher && (cmd => { launched.push(structuredClone(cmd)); return launcher(); })
    }
  });
  function load(file) {
    const src = fs.readFileSync(path.join(ROOT, file), 'utf8');
    const mod = {exports: {}};
    vm.runInContext('(function(module, exports){' + src + '\n})', ctx, {filename: file})(mod, mod.exports);
    return mod.exports;
  }
  if (bundle) vm.runInContext(bundle, ctx, {filename: 'pebble-js-app.js'});
  else {
    modules['@rebble/clay'] = load('node_modules/@rebble/clay/src/js/index.js');
    modules['./config'] = load('src/pkjs/config.js');
    load('src/pkjs/index.js');
  }
  emit('ready');
  return {
    sent, requests, timers, urls, emit, launched, store, radio(offline) { failRadio = offline; },
    latest() { return sent.at(-1); },
    tick(ms) { now += ms; },
    timer() { const t = timers.shift(); now += t.ms; t.fn(); },
    choose(Action, Ticket = sent.at(-1).Ticket) { emit('appmessage', {payload: { Action, Ticket }}); },
    save(values) {
      const fields = Object.entries({...valid, ...values}).map(([k, value]) => [k, {value}]);
      emit('webviewclosed', {response: encodeURIComponent(JSON.stringify(Object.fromEntries(fields)))});
    }
  };
}

test('configuration is separate, never leaks credentials or crosses the game path', () => {
  const p = phone(null);
  assert.equal(p.latest().Phase, 2);
  assert.equal(p.requests.length, 0);
  p.save(valid);
  p.emit('showConfiguration');
  for (const secret of [valid.PebbleID, 'private-account-token', 'private-watch-token']) {
    assert.ok(!p.urls[0].includes(secret));
  }
  assert.ok(p.urls[0].includes('ID salvato'));
  assert.ok(p.urls[0].includes('Beeplet Care'));
  assert.equal(p.requests[0].headers['x-pebble-id'], valid.PebbleID);
  assert.equal(p.requests[0].url, valid.APIServerUrl + '/quick');
  assert.equal(p.requests[0].method, 'GET');
  for (const url of ['https://other.example/watchface', 'https://tama.example/pebble',
                     'https://tama.example/pebble/watchface', 'https://tama.example/state']) {
    p.save({APIServerUrl:url, PebbleID:''});
    assert.equal(p.requests.length, 1);
  }
  p.save({APIServerUrl:'https://other.example/watchface', PebbleID:'replacement'});
  assert.ok(p.requests[0].aborted);
  p.requests[0].respond(status);
  assert.equal(p.latest().Phase, 2);
  assert.equal(p.requests[1].headers['x-pebble-id'], 'replacement');
  p.requests[1].respond(status);
  assert.equal(p.latest().Mask, 63);
  assert.equal(p.latest().Food, 1);
  assert.equal(p.latest().Mood, 3);
  assert.equal(p.latest().PetName, 'Kiko');
  assert.ok(!JSON.stringify(p.sent).includes('replacement'));
  assert.ok(!JSON.stringify(p.sent).includes(revision));
  assert.equal(p.timers.length, 0);
});

test('one POST per confirmed offer, numeric keys, read-only polls and confirmed outcomes', () => {
  for (const [action, name] of ['meal','game','clean','medicine','sitter'].entries()) {
    const p = phone();
    p.requests[0].respond(status);
    const stamp = p.latest().Ticket;
    p.emit('appmessage', {payload: {10000:action+1, 10001:stamp}});
    p.choose(action+1,stamp);
    assert.equal(p.requests.length,2);
    const post=p.requests[1];
    assert.equal(post.method,'POST');
    assert.equal(post.url,valid.APIServerUrl+'/quick');
    assert.deepEqual(post.headers, {'x-pebble-id':valid.PebbleID,'Content-Type':'application/json'});
    assert.deepEqual(JSON.parse(post.body),{action:name, revision});
    if (name==='sitter') post.respond(done(name));
    else {
      post.respond({...status,active:name,accepted:true});
      assert.equal(p.latest().Phase,4);
      p.choose(action+1);
      p.choose(0);
      assert.equal(p.requests.length,2);
      p.timer();
      assert.equal(p.requests[2].method,'GET');
      p.requests[2].respond(done(name,name==='game'?'lost':'done'));
    }
    assert.equal(p.latest().Phase,name==='game'?6:5);
    assert.equal(p.timers.length,0);
    p.choose(action+1, stamp);
    assert.equal(p.requests.filter(r=>r.method==='POST').length,1);
  }
});

test('only offered actions are accepted, stale tickets and competing owners fail closed', () => {
  for (const response of [{available:['game']}, {stale:true}, {active:'lights'}, {paused:true},
    {reason:'watch'}, {reason:'conflict'}, {reason:'busy'}, {revision:null}]) {
    const p = phone();
    p.requests[0].respond({...status,...response});
    p.choose(1);
    assert.equal(p.requests.length,1);
    assert.equal(p.latest().Phase,8);
  }
  const p = phone();
  p.requests[0].respond({...status,sitter:true});
  assert.equal(p.latest().Mask,63);
  p.choose(1,0);
  p.choose('1');
  p.tick(70000);
  p.choose(1);
  assert.equal(p.latest().Phase,8);
  assert.equal(p.requests.length,1);
});

test('a timed-out or rejected command is never repeated or reported as done', () => {
  for (const response of [null, 'junk', {...status,accepted:false}, {...status,accepted:true},
    done('clean'), done('meal','failed'), done('meal','interrupted')]) {
    const p=phone();
    p.requests[0].respond(status);
    p.choose(1);
    if (!response) p.requests[1].ontimeout();
    else p.requests[1].respond(response);
    assert.ok([7,8,11].includes(p.latest().Phase));
    p.requests[1].respond(done('meal'));
    assert.notEqual(p.latest().Phase,5);
    assert.equal(p.timers.length,0);
    p.choose(0);
    assert.equal(p.requests.at(-1).method,'GET');
    assert.equal(p.requests.filter(r=>r.method==='POST').length,1);
  }
});

test('polling and Bluetooth retries are bounded, even if the ROM keeps playing', () => {
  const p=phone();
  p.requests[0].respond(status);
  p.choose(2);
  p.requests[1].respond({...status,accepted:true,active:'game'});
  for(let i=0; p.timers.length && i<15;i++) {
    p.timer();
    assert.equal(p.requests.at(-1).method,'GET');
    p.requests.at(-1).respond({...status,active:'game'});
  }
  assert.equal(p.timers.length,0);
  assert.equal(p.latest().Phase,11);
  assert.ok(p.requests.length<=13);
  p.choose(0);
  p.radio(true);
  p.requests.at(-1).respond(status);
  const postCount=p.requests.length;
  p.timer();
  assert.equal(p.timers.length,0);
  assert.equal(p.requests.length,postCount);
});

test('a server change cancels pending reads without reapplying a previous command', () => {
  const p=phone();
  p.requests[0].respond(status);
  p.choose(1);
  p.requests[1].respond({...status,accepted:true,active:'meal'});
  assert.equal(p.timers.length,1);
  p.save({APIServerUrl:'https://another.example/watchface',PebbleID:'new'});
  assert.equal(p.timers.length,0);
  assert.equal(p.requests.at(-1).method,'GET');
  p.requests.at(-1).respond(status);
  assert.equal(p.latest().Phase,1);
});

test('confirmed game launch invokes the built-in Watch State plugin for TE4P only', async () => {
  const p=phone(valid,()=>Promise.resolve({ok:true}));
  p.requests[0].respond(status);
  const stamp=p.latest().Ticket;
  assert.equal(p.launched.length,0);
  p.choose(6);
  p.choose(6,stamp);
  assert.equal(p.launched.length,0);
  assert.equal(p.requests[1].method,'GET');
  p.requests[1].respond(status);
  await Promise.resolve();
  assert.deepEqual(p.launched,[{plugin:'00000000-0000-0000-0001-000000000007',
    action:'launch_app',args:{uuid:'ea6c2440-8359-41db-b6cf-064522429ce1'}}]);
  assert.equal(p.latest().Phase,10);
  assert.equal(p.requests.length,2);
  assert.equal(p.timers.length,0);
  for(const launch of [undefined,()=>Promise.resolve({ok:false}),()=>Promise.reject(Error())]) {
    const q=phone(valid,launch);
    q.requests[0].respond(status);
    q.choose(6);
    q.requests[1].respond(status);
    await Promise.resolve();
    assert.equal(q.latest().Phase,9);
    assert.equal(q.requests.length,2);
  }
});

test('a concurrent takeover blocks the launch and a new sitter task cannot hide a valid result', () => {
  for (const reason of ['paused','busy','conflict']) {
    const p = phone(valid,()=>Promise.resolve({ok:true}));
    p.requests[0].respond(status);
    p.choose(6);
    p.requests[1].respond({...status,reason});
    assert.equal(p.launched.length,0);
    assert.equal(p.latest().Phase,8);
  }
  const p = phone();
  p.requests[0].respond(status);
  p.choose(1);
  p.requests[1].respond({...status,accepted:true,active:'meal'});
  p.timer();
  p.requests[2].respond({...done('meal'),active:'lights'});
  assert.equal(p.latest().Phase,5);
  assert.equal(p.timers.length,0);
});
