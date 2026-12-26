'use strict';

const {test} = require('node:test');
const assert = require('node:assert/strict');
const {readFileSync} = require('node:fs');
const {execFileSync} = require('node:child_process');
const path = require('node:path');
const vm = require('node:vm');

const root = path.join(__dirname, '../TamaTime');
const file = name => process.env.PBW_PATH
  ? execFileSync('unzip', ['-p', path.resolve(process.env.PBW_PATH), name], {encoding:'utf8'})
  : readFileSync(path.join(root, name), 'utf8');
const manifest = process.env.PBW_PATH ? JSON.parse(file('appinfo.json')) : JSON.parse(file('package.json')).pebble;
const script = file('plugin.js');
const src = {category:'tama', item:'pet'};
const valid = {url:'https://tama.example/tama-link/watchface', id:'sample-secret'};
const state = {
  profile:'P2', life:'alive', age:1, name:'Lumi', food:3, happiness:0, weight:8,
  asleep:true, sick:false, sitter:true, stale:false, paused:false, wake:'07:00',
  need:'Spegni la luce', until:1900003600123, evolutionMinutes:125, revision:'ab'.repeat(16), available:['meal'], active:null, reason:null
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
    let source, config, action;
    vm.runInNewContext(script, {
      Pebble: {
        secureStorage:kv(box.secure),
        registerActionHandler:fn => { action = fn; },
        registerSourceHandler:fn => { source = fn; },
        registerConfigHandler:fn => { config = fn; },
        refreshSources:v => box.updates.push(...v)
      },
      localStorage:kv(box.storage),
      Date:class extends Date { static now() { return box.now; } },
      fetch(url, opts) { box.requests.push({url, ...opts}); return box.reply(); }
    });
    box.connect = (opts={}) => box.storage.set('TAMATIME_LINK',JSON.stringify({
      APIServerUrl:valid.url,PebbleID:valid.id,Dashboard:true,...opts
    }));
    box.configure = (msg = {type:'status'}) => config(msg, result => structuredClone(result));
    box.act = (name = 'care_status',args={}) => action({action:name,args},{
      ok:v=>({...structuredClone(v),data:JSON.parse(v.text)}),
      error:(code,message)=>({code,message})
    });
    box.apply = (ticket,action='meal',sentAt=String(box.now))=>box.act('care_apply',{ticket,action,sentAt});
    box.read = (msg = src) => source(msg, {
      data: value => structuredClone(value),
      error: (code, message) => ({code, message})
    });
  };
  box.start();
  return box;
}

test('the watchface is the sole provider and settings owner, with scoped access to Care', async()=>{
  assert.equal(manifest.watchapp.watchface,true);
  assert.equal(manifest.displayName,'Beeplet');
  assert.equal(manifest.uuid,'6a5604e6-3c50-4762-a960-8f4af9c508fb');
  const spec = manifest.plugin.sources[0];
  assert.equal(spec.category,src.category);
  assert.deepEqual(spec.items,[src.item]);
  assert.equal(spec.suggestedRefreshIntervalSec,60);
  assert.deepEqual(manifest.plugin.actions.map(a=>a.name),['care_status','care_apply']);
  assert.ok(manifest.plugin.actions.every(a=>a.callerPermissions.join()==='PetCare'));
  assert.equal(manifest.plugin.actions[1].requiresConfirmation,true);
  assert.equal(manifest.plugin.definesPermissions[0].kind,'write');
  const html=file(manifest.configPage);
  assert.match(html,/Pebble.sendMessage\('plugin'/);
  assert.match(html,/id="Dashboard"/);
  assert.match(html,/type="password"/);
  assert.doesNotMatch(html,/localStorage|fetch\(|<script src/);
  const p=host();
  assert.deepEqual(await p.read(),{instances:[]});
  assert.equal((await p.act()).code,'AUTH_REQUIRED');
  assert.equal((await p.read({...src,item:'other'})).code,'PLUGIN_UNAVAILABLE');
  assert.deepEqual(p.configure(valid),{connected:false},'the plugin cannot set credentials');
  assert.equal(p.requests.length,0);
  p.connect({Dashboard:false});
  assert.deepEqual(p.configure({type:'refresh'}),{connected:true});
  assert.deepEqual(p.updates,['tama/pet']);
  assert.deepEqual(await p.read(),{instances:[]});
  assert.equal(p.requests.length,0);
  assert.ok((await p.act()).data.ticket, 'Care works while general sharing is off');
  assert.equal(p.storage.size,1);
});

test('one GET across plugin restarts and multiple readings, manifest shapes and safe credentials', async () => {
  const p = host();
  p.connect();
  p.start();
  assert.deepEqual(p.configure(),{connected:true});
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
    assert.ok(!JSON.stringify([data,p.storage.get('beeplet.readings.v5')]).includes(secret));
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
  assert.deepEqual(p.updates,[]);
});

test('reject unsafe destinations, redirects and empty credentials before publishing',async()=>{
  const p=host();
  for(const url of ['https://tama.example/pebble','https://user@tama.example/watchface',
    'http://remote.example/watchface',valid.url+'?x=3',valid.url+'/../watchface']){
    p.connect({APIServerUrl:url});
    assert.deepEqual(await p.read(),{instances:[]});
    assert.equal((await p.act()).code,'AUTH_REQUIRED');
  }
  p.connect({PebbleID:''});
  assert.equal((await p.act()).code,'AUTH_REQUIRED');
  assert.equal(p.requests.length,0);
  p.connect();
  p.reply=async()=>({...response(state),redirected:true});
  assert.equal((await p.read()).code,'PLUGIN_UNAVAILABLE');
  p.reply=async()=>({status:403});
  assert.equal((await p.act()).code,'AUTH_REQUIRED');
});

test('stale, unknown, egg and dead states cannot show false live gauges', async () => {
  const p = host();
  for (const patch of [{stale:true,profile:null},{life:'egg',age:null,food:null,happiness:null,weight:null},
    {life:'dead'}, {life:'unknown'}]) {
    p.reply = async () => response({...state,...patch});
    p.connect(); p.now+=60000;
    const props = (await p.read()).instances[0].properties;
    assert.ok(props.stato && !props.salute && !props.sazieta && !props.risveglio);
  }
  p.reply = async () => response({...state,profile:'P1',wake:null,sitter:false,until:null});
  p.connect(); p.now+=60000;
  assert.equal((await p.read()).instances[0].properties.peso.shortText.text,'8 oz');
});

test('expired data, malformed state, permission refusal and late response after disconnect', async () => {
  const p = host();
  p.connect(); p.now+=60000;
  p.now += 60000;
  p.reply = async () => response({...state,food:5});
  assert.equal((await p.read()).code,'PLUGIN_UNAVAILABLE');
  p.reply = async () => { throw {name:'NotAllowedError',message:valid.id}; };
  const result = await p.read();
  assert.equal(result.code,'PERMISSION_DENIED');
  assert.ok(!JSON.stringify(result).includes(valid.id));
  let release;
  p.reply = () => new Promise(resolve => { release = resolve; });
  const resultAfter = p.read();
  await new Promise(resolve => setImmediate(resolve));
  p.storage.clear();
  release(response(state));
  assert.deepEqual(await resultAfter,{instances:[]});
  assert.equal(p.storage.size,0);
});

test('a newer impression of an egg, death or another profile supersedes the whole old tile',async()=>{
  for(const [flags,life] of [[64,'egg'],[32,'dead'],[0,'alive']]){
    const p=host();
    p.connect();
    await p.read();
    p.now+=2000;
    p.storage.set('beeplet.context.v5',JSON.stringify({generation:0,at:p.now,profile:1,
      bytes:[1,3,3,2,12,flags,0,255,255,255,255,255,255]}));
    p.reply=async()=>response({...state,life,name:'New',profile:'P1'});
    const properties=flags?['stato']:['stato','name'];
    const current=(await p.read({...src,properties})).instances[0].properties;
    assert.equal(p.requests.length,2);
    assert.equal(current.name.shortText.text,'New');
    if(flags) assert.ok(!current.sazieta);
  }
});

test('reject an old in-flight read when the dial has a newer observation',async()=>{
  const p=host();
  p.connect();
  let resolve;
  p.reply=()=>new Promise(fn=>{resolve=fn;});
  const old=p.read();
  p.now+=300;
  p.storage.set('beeplet.context.v5',JSON.stringify({generation:0,at:p.now,profile:2,
    bytes:[1,1,3,2,12,16,0,255,255,255,255,255,255]}));
  resolve(response(state));
  assert.equal((await old).code,'PLUGIN_UNAVAILABLE');
  assert.equal((await p.read({...src,properties:['sazieta']})).instances[0].properties.sazieta.numericValue.value,1);
  assert.equal(p.requests.length,1);
});

test('no account crossing, expired menu, late queued confirmation, invalid action or arbitrary arguments',async()=>{
  const p=host();
  p.connect();
  const t=(await p.act()).data.ticket;
  assert.ok(t);
  assert.equal((await p.apply(t,'medicine')).code,'INVALID_ARGS');
  assert.equal((await p.apply(t,'meal',String(p.now-8500))).code,'INVALID_ARGS');
  assert.equal((await p.act('care_apply',{action:'meal',ticket:t,revision:state.revision})).code,'INVALID_ARGS');
  p.connect({PebbleID:'other',ConnectionEpoch:1});
  assert.equal((await p.apply(t)).code,'INVALID_ARGS');
  const b=(await p.act()).data.ticket;
  p.now+=70000;
  assert.equal((await p.apply(b)).code,'INVALID_ARGS');
  assert.deepEqual(p.requests.map(r=>r.method),['GET','GET']);
});

test('offer is single-use across concurrent calls, a lost reply and provider restarts',async()=>{
  const p=host();
  p.connect();
  const menu=await p.act(), t=menu.data.ticket;
  assert.ok(![valid.id,valid.url,state.revision].some(v=>JSON.stringify(menu).includes(v)));
  p.reply=async()=>{throw new Error(valid.id);};
  const results=await Promise.all([p.apply(t),p.apply(t)]);
  assert.deepEqual(results.map(r=>r.code).sort(),['INVALID_ARGS','UNKNOWN']);
  assert.ok(!JSON.stringify(results).includes(valid.id));
  p.start();
  assert.equal((await p.apply(t)).code,'INVALID_ARGS');
  assert.deepEqual(p.requests.map(r=>r.method),['GET','POST']);
  assert.deepEqual(JSON.parse(p.requests[1].body),{action:'meal',revision:state.revision});
  assert.ok(!JSON.stringify([...p.secure.values()]).includes(state.revision));
  p.connect({ConnectionEpoch:2});
  assert.equal((await p.act('care_status',{ticket:t})).code,'INVALID_ARGS');
});

test('unavailable, busy and stale scenes never offer a command',async()=>{
  const p=host();
  p.connect();
  for(const patch of [{paused:true},{stale:true},{life:'egg'},{active:'sitter'},{reason:'busy'},{reason:'other'}]){
    p.reply=async()=>response({...state,...patch});
    const {data}=await p.act();
    assert.equal(data.ticket,null);
    assert.deepEqual(data.available,[]);
  }
  p.reply=async()=>response({...state,revision:'not-a-revision'});
  assert.equal((await p.act()).code,'UNKNOWN');
});
