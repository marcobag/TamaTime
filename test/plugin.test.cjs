'use strict';

const {test} = require('node:test');
const assert = require('node:assert/strict');
const {readFileSync} = require('node:fs');
const {execFileSync} = require('node:child_process');
const path = require('node:path');
const vm = require('node:vm');

const root = path.join(__dirname, '../TamaPlugin');
const file = name => process.env.PLUGIN_PBW
  ? execFileSync('unzip', ['-p', path.resolve(process.env.PLUGIN_PBW), name], {encoding:'utf8'})
  : readFileSync(path.join(root, name), 'utf8');
const manifest = process.env.PLUGIN_PBW ? JSON.parse(file('appinfo.json')) : JSON.parse(file('package.json')).pebble;
const script = file('plugin.js');
const src = {category:'tama', item:'pet'};
const valid = {type:'connect', url:'https://tama.example/tama-link/watchface', id:'sample-secret'};
const state = {
  profile:'P2', life:'alive', age:1, name:'Lumi', food:3, happiness:0, weight:8,
  asleep:true, sick:false, sitter:true, stale:false, paused:false, wake:'07:00',
  need:'Spegni la luce', until:1900003600123, evolutionMinutes:125, revision:'not-a-tile', available:['meal']
};
const response = body => ({ok:true, json:async () => body});

function host() {
  const box = {
    now:1900000000000, secure: new Map(), storage:new Map(), requests:[], updates:[],
    reply:async () => response(state)
  };
  const kv = map => ({
    getItem:k => map.get(k) || null, setItem:(k,v) => map.set(k,v), removeItem:k => map.delete(k)
  });
  box.start = () => {
    let source, config;
    vm.runInNewContext(script, {
      Pebble: {
        secureStorage:kv(box.secure),
        registerSourceHandler:fn => { source = fn; },
        registerConfigHandler:fn => { config = fn; },
        refreshSources:v => box.updates.push(...v)
      },
      localStorage:kv(box.storage),
      Date:class extends Date { static now() { return box.now; } },
      fetch(url, opts) { box.requests.push({url, ...opts}); return box.reply(); }
    });
    box.configure = (msg = valid) => config(msg, result => structuredClone(result));
    box.read = (msg = src) => source(msg, {
      data: value => structuredClone(value),
      error: (code, message) => ({code, message})
    });
  };
  box.start();
  return box;
}

test('standalone provider, local settings bridge and disconnected state', async () => {
  assert.equal(manifest.projectType,'plugin');
  assert.equal(manifest.displayName,'Beeplet');
  assert.equal(manifest.uuid,'7207a7d5-5c41-42a9-a45e-e2f721deb0a1');
  const spec = manifest.plugin.sources[0];
  assert.equal(spec.category, src.category);
  assert.deepEqual(spec.items, [src.item]);
  assert.equal(spec.suggestedRefreshIntervalSec,60);
  assert.ok(!manifest.plugin.actions);
  const html = file(manifest.configPage);
  assert.match(html,/Pebble.sendMessage\('plugin'/);
  assert.match(html,/type="password"/);
  assert.doesNotMatch(html,/localStorage|fetch\(|<script src/);
  const p = host();
  assert.equal((await p.read()).code,'PLUGIN_UNAVAILABLE');
  assert.equal((await p.read({...src,item:'other'})).code,'PLUGIN_UNAVAILABLE');
  assert.equal(p.requests.length,0);
});

test('one GET across plugin restarts and multiple readings, manifest shapes and safe credentials', async () => {
  const p = host();
  assert.equal((await p.configure()).connected,true);
  assert.ok(p.secure.has('tama.connection.v1'), 'Dashboard keeps its existing connection after renaming');
  p.start();
  const config = await p.configure({type:'settings'});
  assert.deepEqual(config,{url:valid.url,connected:true});
  const data = await p.read();
  const {properties:a,instanceId} = data.instances[0];
  assert.equal(instanceId,'pet');
  assert.equal(data.validUntilMs,p.now + 60000);
  assert.deepEqual(a.sazieta.numericValue,{value:3,min:0,max:4,unit:'/4'});
  assert.equal(a.felicita.numericValue.value,0);
  assert.equal(a.scheda.longText.text,'Lumi · 1 anno');
  assert.equal(a.peso.shortText.text,'8 g');
  assert.equal(a.fine_sitter.timestamp.value,1900003600);
  assert.equal(a.sonno.boolean.value,true);
  assert.equal(a.risveglio.shortText.text,'07:00');
  for (const [key,shapes] of Object.entries(a)) {
    assert.deepEqual(Object.keys(shapes).sort(),manifest.plugin.sources[0].properties[key].slice().sort());
    if (shapes.shortText) assert.ok(Array.from(shapes.shortText.text).length <= 7);
  }
  for (const secret of [valid.id,valid.url,state.revision,'meal']) {
    assert.ok(!JSON.stringify([data,...p.storage.values()]).includes(secret));
  }
  assert.equal(p.requests.length,1);
  assert.equal(p.requests[0].url,valid.url + '/quick');
  assert.equal(p.requests[0].method,'GET');
  assert.equal(p.requests[0].redirect,'error');
  assert.equal(p.requests[0].headers['x-pebble-id'],valid.id);
  p.now += 59999;
  assert.equal((await p.read()).validUntilMs,data.validUntilMs);
  p.now++;
  await Promise.all([p.read(),p.read(),p.read()]);
  assert.equal(p.requests.length,2);
  assert.deepEqual(p.updates,['tama/pet']);
});

test('reject unsafe destinations, preserve current server and clear cache on disconnect', async () => {
  const p = host();
  await p.configure();
  for (const url of ['https://tama.example/pebble','https://user@tama.example/watchface',
    'http://remote.example/watchface',valid.url+'?x=3',valid.url+'/../watchface']) {
    assert.ok((await p.configure({...valid,url})).error);
  }
  assert.ok((await p.configure({...valid,url:'https://other.example/watchface',id:''})).error);
  assert.equal(p.requests.length,1);
  assert.equal((await p.configure({...valid,id:''})).connected,true);
  assert.equal(p.requests[1].headers['x-pebble-id'],valid.id);
  p.reply = async () => ({status:403});
  assert.ok((await p.configure({...valid,id:'bad'})).error);
  assert.ok((await p.read()).instances);
  await p.configure({type:'disconnect'});
  assert.equal(p.storage.size,0);
  assert.equal(p.secure.size,0);
  assert.equal((await p.read()).code,'PLUGIN_UNAVAILABLE');
});

test('stale, unknown, egg and dead states cannot show false live gauges', async () => {
  const p = host();
  for (const patch of [{stale:true,profile:null},{life:'egg',age:null,food:null,happiness:null,weight:null},
    {life:'dead'}, {life:'unknown'}]) {
    p.reply = async () => response({...state,...patch});
    assert.ok((await p.configure()).connected);
    const props = (await p.read()).instances[0].properties;
    assert.ok(props.stato && !props.salute && !props.sazieta && !props.risveglio);
  }
  p.reply = async () => response({...state,profile:'P1',wake:null,sitter:false,until:null});
  await p.configure();
  assert.equal((await p.read()).instances[0].properties.peso.shortText.text,'8 oz');
});

test('expired data, malformed state, permission refusal and late response after disconnect', async () => {
  const p = host();
  await p.configure();
  p.now += 60000;
  p.reply = async () => response({...state,food:5});
  assert.equal((await p.read()).code,'PLUGIN_UNAVAILABLE');
  p.reply = async () => { throw {name:'NotAllowedError',message:valid.id}; };
  const result = await p.read();
  assert.equal(result.code,'PERMISSION_DENIED');
  assert.ok(!result.message.includes(valid.id));
  let release;
  p.reply = () => new Promise(resolve => { release = resolve; });
  const resultAfter = p.read();
  await new Promise(resolve => setImmediate(resolve));
  await p.configure({type:'disconnect'});
  release(response(state));
  assert.equal((await resultAfter).code,'PLUGIN_UNAVAILABLE');
  assert.equal(p.storage.size,0);
});
