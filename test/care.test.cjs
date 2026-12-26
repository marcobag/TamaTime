'use strict';

const test = require('node:test');
const assert = require('node:assert/strict');
const fs = require('node:fs');
const path = require('node:path');
const vm = require('node:vm');

const ROOT = path.join(__dirname, '../TamaCare');
const packaged = process.env.CARE_PBW_PATH;
function extract(name) {
  return require('node:child_process').execFileSync('unzip',
    ['-p', path.resolve(packaged), name], {encoding:'utf8'});
}
const bundle = packaged && extract('pebble-js-app.js');
const source = bundle || fs.readFileSync(path.join(ROOT, 'src/pkjs/index.js'), 'utf8');
const valid = { APIServerUrl: 'https://tama.example/tama-link/watchface', PebbleID: 'retired-test-id' };
const BEEPLET = '6a5604e6-3c50-4762-a960-8f4af9c508fb';
const WATCH_STATE = '00000000-0000-0000-0001-000000000007';
const TE4P = 'ea6c2440-8359-41db-b6cf-064522429ce1';
const ticket = 'offer_1-Opaque';
const status = {ticket, available:['meal','game','clean','medicine','sitter'],
  active:null, last:null, food:1, happiness:3, name:'Kiko', reason:null};
const busy = action => ({ticket:null, available:[], active:action, last:null, accepted:true});
const done = (action, result='done') => ({available:[], active:null, last:{action,result,at:100000}, accepted:true});

function phone(saved=valid, launcher, bridge=true) {
  const handlers = {}, sent = [], requests = [], timers = [], launched = [];
  const store = new Map([['TAMACARE_LINK',JSON.stringify(saved)], ['other','keep']]);
  let now=100000, failRadio=false;
  function emit(name,event) {
    for (const fn of handlers[name] || []) fn(event);
  }
  function invokeAction(cmd) {
    if (cmd.action === 'launch_app') {
      launched.push(structuredClone(cmd));
      return launcher && launcher();
    }
    const request = structuredClone(cmd);
    requests.push(request);
    if (typeof bridge === 'function') return bridge(cmd);
    // Keep callbacks to exercise late resolutions after timeout, revocation
    // and refresh. Replaying a callback must never replay a command.
    return {then(ok,error) {
      request.respond = data => ok({ok:true,text:typeof data==='string'?data:JSON.stringify(data)});
      request.fail = code => ok({ok:false,code});
      request.reject = code => error({code});
    }};
  }
  const ctx=vm.createContext({
    require(name) { assert.equal(name,'message_keys'); return {Action:10000,Ticket:10001}; },
    localStorage: {removeItem:k=>store.delete(k)},
    setTimeout(fn,ms) {const t={fn,ms};timers.push(t);return t;},
    clearTimeout(t) {if (timers.includes(t)) timers.splice(timers.indexOf(t),1);},
    Date:class extends Date {static now(){return now;}},
    Pebble:{
      addEventListener(name,fn) {(handlers[name] ||= []).push(fn);},
      sendAppMessage(packet,ack,nack) {sent.push(structuredClone(packet));(failRadio?nack:ack)();},
      invokeAction:bridge?invokeAction:undefined
    }
  });
  vm.runInContext(source,ctx,{filename:bundle?'pebble-js-app.js':'index.js'});
  emit('ready');
  return {
    sent, requests, timers, emit, launched, store, handlers,
    radio(offline){failRadio=offline;},
    latest(){return sent.at(-1);},
    tick(ms){now+=ms;},
    timer(){const t=timers.shift();now+=t.ms;t.fn();},
    choose(Action, Ticket=sent.at(-1).Ticket) {emit('appmessage',{payload:{Action,Ticket}});}
  };
}

test('Care keeps its identity and requests only scoped plugin access and optional TE4P launch',()=>{
  const manifest=packaged?JSON.parse(extract('appinfo.json')):require(path.join(ROOT,'package.json')).pebble;
  assert.equal(manifest.uuid,'7bcd74b2-2084-4024-a3ee-1ecf3a877ca8');
  assert.equal(manifest.watchapp.watchface,false);
  assert.ok(!(manifest.capabilities||[]).includes('configurable'));
  assert.ok(!manifest.configPage);
  assert.deepEqual(manifest.usesPermissions.map(({name,plugin,required})=>[name,plugin,required]),[
    ['PetCare',BEEPLET,true],['InvokeAction',BEEPLET,true],['LaunchApps',undefined,false]
  ]);
  assert.doesNotMatch(source,/XMLHttpRequest|\bfetch\(|@rebble\/clay|x-pebble-id|\/quick/);
});

test('one connection with no settings page, secrets or network fallback in Care',()=>{
  for(const saved of [null,valid]){
    const p=phone(saved);
    assert.deepEqual([...p.store],[['other','keep']]);
    assert.deepEqual(Object.keys(p.handlers).sort(),['appmessage','ready']);
    assert.equal(p.requests.length,1);
    const first=p.requests[0];
    assert.equal(first.plugin,BEEPLET);
    assert.equal(first.action,'care_status');
    assert.equal(first.timeoutMs,9000);
    assert.equal(p.timers[0].ms,10000);
    assert.deepEqual(first.args,{});
    first.respond({...status,private:'forbidden',revision:'server-only'});
    assert.equal(p.latest().Phase,1);
    assert.equal(p.latest().Mask,63);
    assert.equal(p.latest().Food,1);
    assert.equal(p.latest().Mood,3);
    assert.equal(p.latest().PetName,'Kiko');
    for(const secret of [ticket,valid.PebbleID,valid.APIServerUrl,'forbidden','server-only']){
      assert.ok(!JSON.stringify(p.sent).includes(secret));
    }
    assert.equal(p.timers.length,0);
  }
});

test('without Beeplet, permission or connection, show actionable guidance and allow manual refresh',async()=>{
  for(const [code,phase] of [['PLUGIN_UNAVAILABLE',12],['AUTH_REQUIRED',2],['PERMISSION_DENIED',13],
    ['UNKNOWN',3],['RATE_LIMITED',3],['TIMEOUT',3]]){
    const p=phone();
    p.requests[0].fail(code);
    assert.equal(p.latest().Phase,phase);
    assert.equal(p.timers.length,0);
    p.choose(0);
    p.requests[1].respond(status);
    assert.equal(p.latest().Phase,1);
  }
  assert.equal(phone(valid,null,false).latest().Phase,12);
  for(const action of [()=>Promise.reject({code:'PERMISSION_DENIED'}),()=>{throw {code:'PERMISSION_DENIED'};}]){
    const p=phone(valid,null,action);
    await Promise.resolve();
    assert.equal(p.latest().Phase,13);
    assert.equal(p.timers.length,0);
  }
  const p=phone(valid,null,()=>Promise.resolve({ok:true,text:JSON.stringify(status)}));
  await Promise.resolve();
  assert.equal(p.latest().Phase,1);
  assert.equal(p.timers.length,0);
});

test('one action per confirmed offer, numeric keys, read-only polls bound to the same ticket',()=>{
  for(const [action,name] of ['meal','game','clean','medicine','sitter'].entries()){
    const p=phone();
    p.requests[0].respond(status);
    const stamp=p.latest().Ticket;
    p.emit('appmessage',{payload:{10000:action+1,10001:stamp}});
    p.choose(action+1,stamp);
    assert.equal(p.requests.length,2);
    const submit=p.requests[1];
    assert.equal(submit.plugin,BEEPLET);
    assert.equal(submit.action,'care_apply');
    assert.equal(submit.timeoutMs,9000);
    assert.equal(p.timers[0].ms,10000);
    assert.deepEqual(submit.args,{action:name,ticket,sentAt:'100000'});
    if(name==='sitter') submit.respond(done(name));
    else {
      submit.respond(busy(name));
      assert.equal(p.latest().Phase,4);
      p.choose(action+1);
      p.choose(0);
      assert.equal(p.requests.length,2);
      p.timer();
      assert.equal(p.requests[2].plugin,BEEPLET);
      assert.equal(p.requests[2].action,'care_status');
      assert.equal(p.requests[2].timeoutMs,9000);
      assert.equal(p.timers[0].ms,10000);
      assert.deepEqual(p.requests[2].args,{ticket});
      p.requests[2].respond(done(name,name==='game'?'lost':'done'));
    }
    assert.equal(p.latest().Phase,name==='game'?6:5);
    assert.equal(p.timers.length,0);
    p.choose(action+1,stamp);
    assert.equal(p.requests.filter(r=>r.action==='care_apply').length,1);
    assert.ok(!JSON.stringify(p.sent).includes(ticket));
  }
});

test('only offered actions are accepted, stale tickets and competing owners fail closed',()=>{
  for(const response of [{available:['game']},{stale:true},{active:'lights'},{paused:true},
    {reason:'watch'},{reason:'conflict'},{reason:'busy'},{ticket:null}]){
    const p=phone();
    p.requests[0].respond({...status,...response});
    p.choose(1);
    assert.equal(p.requests.length,1);
    assert.equal(p.latest().Phase,8);
  }
  for(const offer of ['',{},'a'.repeat(65),'wrong offer']){
    const p=phone();
    p.requests[0].respond({...status,ticket:offer});
    assert.equal(p.latest().Phase,3);
    assert.equal(p.timers.length,0);
  }
  const p=phone();
  p.requests[0].respond({...status,sitter:true});
  assert.equal(p.latest().Mask,63);
  p.choose(1,0);
  p.choose('1');
  p.tick(70000);
  p.choose(1);
  assert.equal(p.latest().Phase,8);
  assert.equal(p.requests.length,1);
});

test('timeout, malformed reply and rejection never repeat a command or falsely report success',()=>{
  for(const response of [null,'junk',{...status,accepted:false},{...status,accepted:true},
    done('clean'),done('meal','failed'),done('meal','interrupted')]){
    const p=phone();
    p.requests[0].respond(status);
    p.choose(1);
    if(!response) p.timer();
    else p.requests[1].respond(response);
    assert.ok([7,8,11].includes(p.latest().Phase));
    p.requests[1].respond(done('meal'));
    assert.notEqual(p.latest().Phase,5);
    assert.equal(p.timers.length,0);
    p.choose(0);
    assert.equal(p.requests.at(-1).action,'care_status');
    assert.equal(p.requests.filter(r=>r.action==='care_apply').length,1);
  }
  for(const [code,phase] of [['INVALID_ARGS',8],['UNKNOWN',11],['TIMEOUT',11]]){
    const p=phone();
    p.requests[0].respond(status);
    p.choose(1);
    p.requests[1].fail(code);
    assert.equal(p.latest().Phase,phase);
    assert.equal(p.timers.length,0);
  }
});

test('polling and Bluetooth retries are bounded, even if the ROM keeps playing',()=>{
  const p=phone();
  p.requests[0].respond(status);
  p.choose(2);
  p.requests[1].respond(busy('game'));
  for(let i=0;p.timers.length && i<15;i++){
    p.timer();
    assert.equal(p.requests.at(-1).action,'care_status');
    assert.deepEqual(p.requests.at(-1).args,{ticket});
    p.requests.at(-1).respond(busy('game'));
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

test('lost permission or changed account stops result checks without replay or automatic relinking',()=>{
  for(const code of ['AUTH_REQUIRED','INVALID_ARGS','PERMISSION_DENIED']){
    const p=phone();
    p.requests[0].respond(status);
    p.choose(1);
    p.requests[1].respond(busy('meal'));
    p.timer();
    assert.deepEqual(p.requests[2].args,{ticket});
    p.requests[2].fail(code);
    assert.equal(p.timers.length,0);
    assert.equal(p.latest().Phase,11);
    p.choose(0);
    assert.deepEqual(p.requests.at(-1).args,{});
    p.requests.at(-1).respond({...status,ticket:'next'});
    p.requests[2].respond(done('meal'));
    assert.equal(p.latest().Phase,1);
    assert.equal(p.requests.filter(r=>r.action==='care_apply').length,1);
  }
});

test('confirmed game launch invokes the built-in Watch State plugin for TE4P only',async()=>{
  const p=phone(valid,()=>Promise.resolve({ok:true}));
  p.requests[0].respond(status);
  const stamp=p.latest().Ticket;
  assert.equal(p.launched.length,0);
  p.choose(6);
  p.choose(6,stamp);
  assert.equal(p.launched.length,0);
  assert.equal(p.requests[1].action,'care_status');
  assert.deepEqual(p.requests[1].args,{});
  p.requests[1].respond(status);
  await Promise.resolve();
  assert.deepEqual(p.launched,[{plugin:WATCH_STATE,action:'launch_app',args:{uuid:TE4P},timeoutMs:9000}]);
  assert.equal(p.latest().Phase,10);
  assert.equal(p.requests.length,2);
  assert.equal(p.timers.length,0);
  for(const launch of [undefined,()=>Promise.resolve({ok:false}),()=>Promise.reject(Error())]){
    const q=phone(valid,launch);
    q.requests[0].respond(status);
    q.choose(6);
    q.requests[1].respond(status);
    await Promise.resolve();
    assert.equal(q.latest().Phase,9);
    assert.equal(q.requests.length,2);
  }
});

test('launch watchdog outlasts the plugin timeout and ignores late success without retrying',async()=>{
  let resolve;
  const p=phone(valid,()=>new Promise(f=>{resolve=f;}));
  p.requests[0].respond(status);
  p.choose(6);
  p.requests[1].respond(status);
  assert.equal(p.launched[0].timeoutMs,9000);
  assert.equal(p.timers[0].ms,10000);
  p.timer();
  assert.equal(p.latest().Phase,9);
  resolve({ok:true});
  await Promise.resolve();
  assert.equal(p.latest().Phase,9);
  assert.equal(p.launched.length,1);
  assert.equal(p.timers.length,0);
});

test('a concurrent takeover blocks the launch and a new sitter task cannot hide a valid result',()=>{
  for(const reason of ['paused','busy','conflict']){
    const p=phone(valid,()=>Promise.resolve({ok:true}));
    p.requests[0].respond(status);
    p.choose(6);
    p.requests[1].respond({...status,reason});
    assert.equal(p.launched.length,0);
    assert.equal(p.latest().Phase,8);
  }
  const p=phone();
  p.requests[0].respond(status);
  p.choose(1);
  p.requests[1].respond(busy('meal'));
  p.timer();
  p.requests[2].respond({...done('meal'),active:'lights'});
  assert.equal(p.latest().Phase,5);
  assert.equal(p.timers.length,0);
});

test('a late permission prompt or abandoned menu read cannot overwrite a newer menu',()=>{
  const p=phone();
  assert.equal(p.timers[0].ms,10000);
  p.timer();
  assert.equal(p.latest().Phase,3);
  assert.equal(p.requests.length,1);
  p.choose(0);
  p.requests[0].respond(status);
  assert.equal(p.latest().Phase,3);
  p.requests[1].respond({...status,ticket:'current',name:'Current'});
  assert.equal(p.latest().PetName,'Current');
  p.choose(1);
  assert.deepEqual(p.requests.at(-1).args,{ticket:'current',action:'meal',sentAt:'110000'});
  p.tick(10001);
  p.requests.at(-1).respond(done('meal'));
  assert.equal(p.latest().Phase,11);
  assert.equal(p.requests.length,3);
  assert.equal(p.timers.length,0);
});
