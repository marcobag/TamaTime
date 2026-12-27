'use strict';

// The calendar subscription is owned by the phone, separate from the pet
// service, Dashboard and persistent preferences. Never cache titles on disk.
var feed = null, status = 'off', hidden = false, generation = 0;
var rows = [], since = 0, until = 0;
var lastFull = '', lastSent = 0;

function reset() {
  rows = [];
  since = until = lastSent = 0;
  lastFull = '';
}

function text(p) {
  var a = p && p.longText && p.longText.text;
  var b = p && p.shortText && p.shortText.text;
  return (typeof a === 'string' ? a : typeof b === 'string' ? b : '').slice(0,160)
    .replace(/[\x00-\x20\x7f-\x9f\u200b-\u200f\u2028-\u202e\u2066-\u2069\ud800-\udfff]+/g,' ').trim();
}

function flag(p) { return !!(p && p.boolean && p.boolean.value === true); }
function stamp(p) { return p && p.timestamp && p.timestamp.value; }

// Calendar names stay on the phone. Derive a stable accent, even when
// the provider changes the order of calendars. Gray means names are hidden.
function accent(name) {
  var index = 0;
  for (var i=0; i<name.length; ++i) index = ((index*31) + name.charCodeAt(i)) >>> 0;
  return index % 3;
}

function read(instance, index) {
  var p = instance && instance.properties;
  if (!p || flag(p.all_day) || flag(p.cancelled) || flag(p.canceled) || flag(p.declined) ||
      /^(cancelled|canceled|declined|rejected)$/i.test(text(p.status)) ||
      /^(declined|rejected)$/i.test(text(p.response_status))) return;
  var start = stamp(p.starts_at), end = stamp(p.ends_at);
  if (!Number.isSafeInteger(start) || !Number.isSafeInteger(end) || start < 0 ||
      end <= start || end > 0xffffffff) return;
  var mask = hidden || flag(p.private) || flag(p.is_private) || /^private$/i.test(text(p.visibility));
  rows.push({start:start*1000, end:end*1000, index:index,
    title:mask ? 'Impegno privato' : text(p.name) || 'Appuntamento',
    color:mask ? 3 : accent(text(p.calendar))});
}

function subscribe(enabled, hide, restart) {
  if (enabled && feed && !restart && hidden===hide) return;
  var version = ++generation;
  if (feed) { try { feed.unsubscribe(); } catch (e) {} }
  reset();
  feed = null;
  hidden = hide;
  status = 'off';
  if (!enabled) return;
  if (typeof Pebble.subscribeToSource !== 'function') { status='unsupported'; return; }
  status = 'waiting';
  function error() {
    if (version !== generation) return;
    reset();
    status = 'error';
  }
  try {
    var props = ['starts_at','ends_at','all_day'];
    if (!hidden) props.push('name','calendar');
    feed = Pebble.subscribeToSource({
      category:'calendar', item:'event', properties:props,
      onError:error,
      onData:function(data) {
        if (version !== generation) return;
        if (!data || !Array.isArray(data.instances)) { error(); return; }
        try {
          since=Date.now();
          until=since+30*60*1000;
          if (Number.isFinite(data.validUntilMs) && data.validUntilMs>0)
            until=Math.min(until,data.validUntilMs);
          rows=[];
          data.instances.forEach(read);
          rows.sort(function(a,b) { return a.start-b.start || a.index-b.index; });
          status='ok';
        } catch(e) { error(); }
      }
    });
  } catch (e) { error(); }
}

function snapshotTTL(now) {
  return Math.min(125,Math.floor((until-now)/1000));
}

// A shorter meeting can temporarily cover a longer one. Only reserve a
// packet slot if the watch could show the older event before this snapshot
// expires. Keep the first upcoming event and its real simultaneous count.
function resumeEvent(first, now, deadline, active, next) {
  var at=active.end, fallback=null;
  if (next[0] && next[0].start<=at) at=Math.max(at,next[0].end);
  if (at>=deadline || (next[1] && next[1].start<=at)) return null;
  for (var i=0; i<rows.length && rows[i].start<=now; ++i) {
    var e=rows[i];
    if (e.start>=first && e.end>at && (!fallback || fallback.start<e.start)) fallback=e;
  }
  return fallback;
}

function today(now) {
  var date=new Date(now), y=date.getFullYear(), m=date.getMonth(), d=date.getDate();
  var first=+new Date(y,m,d), tomorrow=+new Date(y,m,d+1);
  var active=null, next=[], matches=[];
  if (status!=='ok' || now<since || now>=until) return [];
  for (var i=0; i<rows.length; ++i) {
    var e=rows[i];
    if (e.start>=tomorrow) break;
    if (e.end<=now || e.start<first) continue;
    if (e.start<=now) {
      if (!active || active.start<e.start) active=e;
    } else {
      if (next.length>=3 && e.start>next[2].start) break;
      next.push(e);
    }
  }
  if (active) matches.push(active);
  matches=matches.concat(next).slice(0,3);
  if (active) {
    var deadline=Math.min(tomorrow,now+snapshotTTL(now)*1000);
    var fallback=resumeEvent(first,now,deadline,active,next);
    if (fallback) matches.splice(2,1,fallback);
  }
  return matches.map(function(e) {
    var start=new Date(e.start), end=new Date(e.end);
    var a=start.getHours()*60+start.getMinutes();
    var b=end.getHours()*60+end.getMinutes()+(e.end>=tomorrow?1440:0);
    var extra=0;
    for (var j=0; j<next.length && next[j].start<=e.start; ++j)
      if (next[j].start===e.start && next[j]!==e) ++extra;
    return {start:a,end:Math.max(a+1,b),title:e.title,color:e.color,extra:Math.min(99,extra),active:e.start<=now};
  });
}

function preview() {
  var items=today(Date.now());
  var e=items[0];
  if (e && e.active && items[1] && !items[1].active) e=items[1];
  return {AgendaStatus:status!=='ok'?status:Date.now()>=until?'waiting':e?'ok':'empty',
    NextTime:!e?'':e.active?'Ora':('0'+Math.floor(e.start/60)).slice(-2)+':'+('0'+e.start%60).slice(-2),
    NextColor:e?e.color:3,NextTitle:e?e.title:''};
}

// The low six bits carry the UTF-8 byte length. Keep all 63 bytes if
// possible, or add three ASCII dots at the last complete character.
// No TextEncoder dependency on older PebbleKit JS hosts.
function titleBytes(s) {
  var out=[], boundary=0;
  for (var i=0; i<s.length; ++i) {
    var n=s.charCodeAt(i);
    var length=n<128?1:n<2048?2:3;
    if (out.length+length>63) {
      out.length=boundary;
      out.push(46,46,46);
      break;
    }
    if (length===1) out.push(n);
    else if (length===2) out.push(192|(n>>6),128|(n&63));
    else out.push(224|(n>>12),128|((n>>6)&63),128|(n&63));
    if (out.length<=60) boundary=out.length;
  }
  return out;
}

// At most 213 bytes, within the 768-byte modern watch inbox even with a full
// 448-byte motion clip. Acknowledge identical snapshots with two bytes
// only if the watch confirmed it still has the previous one in RAM.
function packet(cached) {
  var now=Date.now(), date=new Date(now), items=today(now);
  var ttl=snapshotTTL(now);
  if (!items.length || ttl<1) return [0];
  var out=[1,ttl,date.getFullYear()-2000,date.getMonth()+1,date.getDate(),items.length];
  items.forEach(function(e) {
    var name=titleBytes(e.title);
    out.push(e.start&255,e.start>>8,e.end&255,e.end>>8,(e.color<<6)|name.length,e.extra);
    out=out.concat(name);
  });
  if (cached && now>=lastSent && now-lastSent<600000 && lastFull===out.slice(2).join(',')) return [2,ttl];
  return out;
}

function accepted(data) {
  if (!data || data[0]===2) return;
  lastFull=data[0]===1 ? data.slice(2).join(',') : '';
  lastSent=Date.now();
}

module.exports={subscribe:subscribe,preview:preview,packet:packet,accepted:accepted};
