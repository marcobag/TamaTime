'use strict';

// PBW_PATH=... CARE_PBW_PATH=... node --test test/flow.test.cjs
// Only the two packaged scripts and their embedded provider are executed.
// The watch, network, plugin dispatcher, clock and stores are all local fakes.
const test = require('node:test');
const assert = require('node:assert/strict');
const {execFileSync} = require('node:child_process');
const {existsSync} = require('node:fs');
const {resolve} = require('node:path');
const vm = require('node:vm');

const {PBW_PATH, CARE_PBW_PATH} = process.env;
const available = [PBW_PATH, CARE_PBW_PATH].every(file => file && existsSync(file));
const file = (pbw, name) => execFileSync('unzip', ['-p',resolve(pbw),name], {encoding:'utf8'});
const settle = () => new Promise(resolve => setImmediate(resolve));
const store = map => ({
  getItem: key => map.get(key) ?? null,
  setItem: (key, value) => { map.set(key, String(value)); },
  removeItem: key => { map.delete(key); }
});

// A 1x1 sprite walks one cell and returns to the confirmed still.
function motion(x) {
  return [1,0,2,2,128 >> x,...Array(63).fill(0),1,3,1,1,1,x,144,x+1,144,x,144];
}

test('one 4.3 connection, animated dial, shared Dashboard reading and a single confirmed Care POST',
  {skip: available ? false : 'Build both PBWs and set PBW_PATH and CARE_PBW_PATH'}, async () => {
    const face = JSON.parse(file(PBW_PATH, 'appinfo.json'));
    const care = JSON.parse(file(CARE_PBW_PATH, 'appinfo.json'));
    assert.equal(face.uuid, '6a5604e6-3c50-4762-a960-8f4af9c508fb');
    assert.equal(care.uuid, '7bcd74b2-2084-4024-a3ee-1ecf3a877ca8');
    assert.ok(!care.usesPermissions.some(p => ['Internet','LocalNetwork'].includes(p.name)));
    const provider = file(PBW_PATH, face.plugin.script);
    const url = 'https://tama.example/tama-link/watchface', id = 'sample-secret';
    const saved = {APIServerUrl:url, PebbleID:id, Style:2, MotionMode:1, SwapScreens:true, PowerHistory:true};
    const oldCare = {APIServerUrl:'https://old.example/watchface', PebbleID:'retired-care-secret'};
    const shared = new Map([['TAMATIME_LINK',JSON.stringify(saved)]]);
    const isolated = new Map([['TAMACARE_LINK',JSON.stringify(oldCare)]]);
    const secure = new Map();
    const revision = 'ab'.repeat(16);
    const status = {
      profile:'P2', life:'alive', name:'Lumi', age:3, weight:12, weightUnit:'g', food:1, happiness:3,
      asleep:false, sick:false, need:'Ho fame', wake:null, evolutionMinutes:45,
      sitter:false, until:null, paused:false, stale:false, available:['meal','game'],
      active:null, last:null, reason:null, revision
    };
    const context = [1,1,3,3,12,16,3,255,255,45,0,255,255];
    const requests = [], calls = [], replies = [], timers = new Map();
    let now = 1900000000000, timerId = 0, submitted = false;
    const globals = {
      Date:class extends Date { static now() { return now; } },
      setTimeout(fn,ms) { timers.set(++timerId,{fn,ms}); return timerId; },
      clearTimeout(key) { timers.delete(key); }
    };
    class Xhr {
      constructor() { this.headers = {}; }
      open(method,address) { this.method = method; this.url = address; }
      setRequestHeader(k,v) { this.headers[k] = v; }
      send() { requests.push(this); }
      respond(x) {
        this.status = 200;
        this.responseText = JSON.stringify({motion:motion(x),context});
        this.onload();
      }
    }

    // Discard all plugin globals between calls, including between submission
    // and result retrieval. Only Beeplet shares its local store with the plugin.
    async function plugin(kind, request) {
      const handlers = {};
      vm.runInNewContext(provider, {
        ...globals, localStorage:store(shared),
        Pebble:{
          secureStorage:store(secure), registerConfigHandler() {}, refreshSources() {},
          registerSourceHandler(fn) { handlers.source = fn; },
          registerActionHandler(fn) { handlers.action = fn; }
        },
        async fetch(address, opts) {
          requests.push({url:address,method:opts.method || 'GET',headers:opts.headers,body:opts.body});
          let data = status;
          if (opts.method === 'POST') {
            submitted = true;
            data = {...status,accepted:true,available:[],revision:null,active:'meal'};
          } else if (submitted) {
            data = {...status,food:2,need:null,revision:'cd'.repeat(16),
              last:{action:'meal',result:'done',at:now}};
          }
          return {ok:true,status:200,url:address,json:async () => data};
        }
      }, {filename:'Beeplet/plugin.js'});
      let reply;
      await handlers[kind](request, {
        ok: data => { reply = {ok:true,...data}; },
        data: data => { reply = data; },
        error: (code,message) => { reply = {ok:false,code,message}; }
      });
      assert.ok(reply, 'plugin must reply to each request');
      replies.push(structuredClone(reply));
      return replies.at(-1);
    }

    function start(pbw, storage, transport) {
      const events = {}, sent = [];
      const emit = (event,data) => (events[event] || []).forEach(fn => fn(data));
      vm.runInNewContext(file(pbw,'pebble-js-app.js'), {
        ...globals, localStorage:store(storage),
        ...(pbw===PBW_PATH ? {XMLHttpRequest:Xhr} : {}),
        Pebble:{
          getActiveWatchInfo: () => ({platform:'emery'}),
          getAccountToken: () => '', getWatchToken: () => '',
          addEventListener(event,fn) { (events[event] ||= []).push(fn); },
          sendAppMessage(packet,ack) { sent.push(structuredClone(packet)); ack(); },
          ...transport
        }
      }, {filename:storage===shared?'Beeplet/pkjs':'Care/pkjs'});
      emit('ready');
      return {sent, emit};
    }

    const dial = start(PBW_PATH, shared);
    assert.equal(dial.sent[0].Configured,1);
    assert.equal(dial.sent[0].MotionMode,1);
    assert.equal(dial.sent[0].Studio,2);
    assert.equal(dial.sent[0].SwapScreens,1);
    assert.equal(requests.length,1);
    assert.equal(requests[0].headers['X-Tama-Power'],undefined);
    requests[0].respond(0);
    assert.deepEqual(dial.sent.at(-1).MotionData,motion(0));
    const source = {category:'tama',item:'pet'};
    assert.ok(!(await plugin('source',source)).instances?.length, 'Dashboard starts private');
    const settings = {type:'look',Dashboard:true,BatteryView:1};
    let result;
    dial.emit('configmessage',{data:settings,respond:v => { result = v; }});
    assert.equal(result.ok,true);
    assert.equal(JSON.parse(shared.get('TAMATIME_LINK')).Dashboard,true);
    const appearance = dial.sent.at(-1);
    assert.equal(appearance.DialPrefs & 3,1);
    assert.equal(requests.length,1,'settings do not poll');
    now += 60000;
    const payload = {[face.messageKeys.RequestState]:0x65021254,[face.messageKeys.Draws]:120};
    dial.emit('appmessage',{payload});
    dial.emit('appmessage',{payload});
    assert.equal(requests.length,2,'one transfer at the minute boundary');
    assert.equal(requests[1].headers['X-Tama-Power'],'2,84,0,0,1,0,1,2,1,2,120');
    requests[1].respond(2);
    assert.deepEqual(dial.sent.at(-1).MotionData,motion(2));
    assert.deepEqual(dial.sent.at(-1).ContextData,context);
    assert.equal(timers.size,0);
    const vitals=await plugin('source',{...source,properties:['sazieta','felicita','peso']});
    assert.equal(vitals.instances[0].properties.sazieta.numericValue.value,1);
    assert.equal(vitals.instances[0].properties.peso.shortText.text,'12 g');
    assert.equal(requests.length,2,'Dashboard uses the compact minute snapshot');

    const app = start(CARE_PBW_PATH,isolated,{
      invokeAction(cmd) {
        calls.push(structuredClone(cmd));
        return plugin('action',{action:cmd.action,args:structuredClone(cmd.args)});
      }
    });
    await settle();
    assert.ok(!isolated.has('TAMACARE_LINK'));
    const menu = app.sent.at(-1);
    assert.equal(menu.Phase,1);
    assert.ok(menu.Mask & 1);
    assert.equal(menu.Food,1);
    assert.equal(requests.length,3);
    const tile = await plugin('source',source);
    assert.equal(tile.instances[0].properties.sazieta.numericValue.value,1);
    assert.equal(requests.length,3,'Dashboard reuses the current Care reading');
    assert.equal(timers.size,0,'no menu poll');
    const confirm = {payload:{[care.messageKeys.Action]:1,[care.messageKeys.Ticket]:menu.Ticket}};
    app.emit('appmessage',confirm);
    app.emit('appmessage',confirm);
    await settle();
    assert.equal(app.sent.at(-1).Phase,4);
    assert.equal(timers.size,1);
    const [[key,timer]] = timers;
    timers.delete(key);
    now += timer.ms;
    timer.fn();
    await settle();
    assert.equal(app.sent.at(-1).Phase,5);
    assert.equal(timers.size,0);
    assert.deepEqual(calls.map(c=>c.action),['care_status','care_apply','care_status']);
    assert.ok(calls.every(c=>c.plugin===face.uuid));
    assert.deepEqual(JSON.parse(requests[3].body),{action:'meal',revision});
    assert.equal((await plugin('source',source)).instances[0].properties.sazieta.numericValue.value,2);

    const again = start(PBW_PATH,shared);
    assert.deepEqual(again.sent[0],appearance,'saved appearance survives returning from Care');
    assert.deepEqual(requests.map(r=>r.method+' '+r.url.slice(url.length)),[
      'GET /state','GET /state','GET /quick','POST /quick','GET /quick','GET /state'
    ]);
    assert.ok(requests.every(r=>r.url.startsWith(url+'/') && r.headers['x-pebble-id']===id));
    for (const r of requests.filter(r => r.url === url + '/state')) {
      assert.equal(r.headers['X-Tama-Motion'],'1');
      assert.equal(r.headers['X-Tama-Context'],'1');
    }
    assert.equal(requests.at(-1).headers['X-Tama-Power'],undefined);
    requests.at(-1).respond(3);
    assert.deepEqual(again.sent.at(-1).MotionData,motion(3));
    const exposed = JSON.stringify([dial.sent,again.sent,calls,replies,app.sent,[...isolated]]);
    for (const secret of [url,id,oldCare.PebbleID,revision,'cd'.repeat(16)]) {
      assert.ok(!exposed.includes(secret),'private data crossed the component boundary');
    }
  });
