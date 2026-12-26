'use strict';

var keys = require('message_keys');
var BEEPLET = '6a5604e6-3c50-4762-a960-8f4af9c508fb';
var actions = ['', 'meal', 'game', 'clean', 'medicine', 'sitter'];
var offer, offered = 0, expiry, ticket = Math.floor(Date.now() % 60000), serial = 0, active, poll, task, sending, pending;
var READY = 1, SETUP = 2, OFFLINE = 3, WORKING = 4, DONE = 5, LOST = 6, FAILED = 7,
    DENIED = 8, LAUNCH_ERROR = 9, LAUNCHED = 10, UNKNOWN = 11, NEED_BEEPLET = 12, NEED_PERMISSION = 13;
var WATCH_STATE = '00000000-0000-0000-0001-000000000007';
var TE4P = 'ea6c2440-8359-41db-b6cf-064522429ce1';
// Let Pebble expire each invocation before the local watchdog releases the UI.
var ACTION_TIMEOUT_MS = 9000, WATCHDOG_MS = 10000;

// Care 4.x had its own settings. Never read or fall back to those credentials.
try { localStorage.removeItem('TAMACARE_LINK'); } catch (e) { /* Storage may be disabled. */ }

// Coalesce status packets. A Bluetooth retry never repeats an HTTP operation.
function flush() {
  if (sending && Date.now() - sending.at < 8000 || !pending) return;
  var current = pending;
  pending = null;
  sending = current;
  current.at = Date.now();
  function finish(ok) {
    if (sending !== current) return;
    sending = null;
    if (!ok && !pending && current.ticket === ticket && current.retry) {
      current.retry = false;
      pending = current;
      setTimeout(flush, 400);
    } else flush();
  }
  try {
    Pebble.sendAppMessage(current.packet, function () { finish(true); }, function () { finish(false); });
  } catch (e) { finish(false); }
}

function report(phase, payload) {
  ticket = ticket % 65534 + 1;
  var packet = payload || {};
  packet.Phase = phase;
  packet.Ticket = ticket;
  pending = { packet: packet, ticket: ticket, retry: true };
  flush();
}

function clearTask() {
  serial++;
  if (poll) clearTimeout(poll);
  poll = null;
  if (active) clearTimeout(active.timeout);
  active = task = offer = null;
  offered = 0;
}

function stop(phase, payload) {
  clearTask();
  report(phase, payload);
}

function level(n) {
  return n === (n | 0) && n >= 0 && n <= 4 ? n : 255;
}

function status(d) {
  if (d.paused || d.reason === 'paused') return 2;
  if (d.reason === 'watch') return 3;
  if (d.reason === 'conflict') return 4;
  if (d.active || d.reason === 'busy') return 5;
  if (d.reason === 'unsupported') return 6;
  if (d.stale || d.reason === 'stale') return 1;
  if (d.sick) return 7;
  if (d.asleep) return 8;
  if (d.sitter) return 9;
  return 0;
}

function valid(d, menu) {
  return d && typeof d === 'object' && Array.isArray(d.available) &&
    (d.active === null || typeof d.active === 'string' && d.active.length <= 16) &&
    (!menu || d.ticket === null || typeof d.ticket === 'string' && /^[a-zA-Z0-9_-]{1,64}$/.test(d.ticket));
}

// Opening the full game can take the server away from another player.
// Check ownership both when drawing the menu and immediately before launch.
function canOpen(state) {
  return [1, 2, 4, 5].indexOf(state) === -1;
}

function show(d) {
  var state = status(d), mask = 0;
  if (d.ticket && !d.active && (!state || state >= 7)) {
    for (var i = 1; i < actions.length; i++) {
      if (d.available.indexOf(actions[i]) !== -1) mask |= 1 << (i - 1);
    }
  }
  clearTask();
  offer = mask ? d.ticket : null;
  if (canOpen(state)) mask |= 32;
  offered = mask;
  expiry = Date.now() + 70000;
  var name = typeof d.name === 'string' && d.name.trim() || 'Beeplet Care';
  var elapsed = d.last && Date.now() - d.last.at;
  var recent = d.last && !d.active && elapsed >= 0 && elapsed < 120000 && actions.indexOf(d.last.action) > 0;
  report(READY, { Recent: recent ? (d.last.result === 'done' ? 1 : d.last.result === 'lost' ? 2 : 3) : 0,
    Mask: mask, Food: level(d.food), Mood: level(d.happiness), Status: state,
    PetName: name.replace(/[\x00-\x1f\x7f]/g, '').slice(0, 15).replace(/[\ud800-\udbff]$/, '') });
}

// Bound result checks. No timers run in the background or while reading the menu.
function waitForResult(d) {
  var name = actions[task.action];
  // An automatic sitter action can start between two result checks.
  if (!d.active || d.last && d.last.action === name) {
    var last = d.last;
    if (!last || last.action !== name || typeof last.at !== 'number') return stop(UNKNOWN);
    var phase = last.result === 'done' ? DONE : last.result === 'lost' ? LOST :
      last.result === 'failed' || last.result === 'interrupted' ? FAILED : UNKNOWN;
    return stop(phase, {Work: task.action});
  }
  if (d.active !== name || Date.now() >= task.until || task.checks >= 11) return stop(UNKNOWN);
  var delay = [3000, 5000, 7000, 9000][Math.min(task.checks++, 3)];
  if (task.action === 2 && task.checks > 3) delay = 10000;
  var version = serial;
  report(WORKING, { Work: task.action });
  poll = setTimeout(function () {
    poll = null;
    if (version === serial && task) fetchQuick(false);
  }, delay);
}

// Use the plugin embedded in the watchface. The opaque offer is kept on the
// phone. The watch only sees a small, independent per-menu UI stamp.
function fetchQuick(apply) {
  var isCare = task && task.action !== 6;
  var args = isCare ? {ticket: task.ticket} : {};
  if (apply) {
    args.action = actions[task.action];
    args.sentAt = String(Date.now());
  }
  if (typeof Pebble.invokeAction !== 'function') return stop(NEED_BEEPLET);
  var call = active = {at: Date.now()};

  function fail(code) {
    if (active !== call) return;
    // Once a command has been accepted even a lost read leaves its
    // outcome unknown. A timeout never sends another command.
    if (isCare && !apply) return stop(UNKNOWN);
    if (code === 'PERMISSION_DENIED') return stop(NEED_PERMISSION);
    if (code === 'AUTH_REQUIRED') return stop(SETUP);
    if (code === 'PLUGIN_UNAVAILABLE') return stop(NEED_BEEPLET);
    if (code === 'INVALID_ARGS') return stop(DENIED);
    stop(isCare ? UNKNOWN : task ? LAUNCH_ERROR : OFFLINE);
  }

  function result(reply) {
    if (active !== call) return;
    if (Date.now() - call.at >= WATCHDOG_MS || Date.now() < call.at) return fail();
    if (!reply || reply.ok !== true) return fail(reply && reply.code);
    var d;
    try { d = JSON.parse(reply.text); } catch (e) { return fail(); }
    if (!valid(d, !task)) return fail();
    clearTimeout(call.timeout);
    active = null;
    if (!task) return show(d);
    if (task.action === 6) return canOpen(status(d)) ? launchGame() : stop(DENIED);
    if (apply && d.accepted !== true) return stop(d.accepted === false ? DENIED : UNKNOWN);
    waitForResult(d);
  }

  call.timeout = setTimeout(function () { fail(); }, WATCHDOG_MS);
  try {
    Pebble.invokeAction({plugin: BEEPLET, action: apply ? 'care_apply' : 'care_status',
      args: args, timeoutMs: ACTION_TIMEOUT_MS})
      .then(result, function (e) { fail(e && e.code); });
  } catch (e) { fail(e && e.code); }
}

// The built-in Watch State plugin is addressed explicitly. Never dispatch
// launch_app to an arbitrary third-party plugin. No read-apps permission needed.
function launchGame() {
  var version = serial;
  function finished(ok) {
    if (version === serial) stop(ok ? LAUNCHED : LAUNCH_ERROR);
  }
  if (typeof Pebble.invokeAction !== 'function') return finished(false);
  poll = setTimeout(function () { finished(false); }, WATCHDOG_MS);
  try {
    Pebble.invokeAction({plugin: WATCH_STATE, action: 'launch_app', args: {uuid: TE4P},
      timeoutMs: ACTION_TIMEOUT_MS})
      .then(function (r) { finished(!!r && r.ok === true); }, function () { finished(false); });
  } catch (e) { finished(false); }
}

Pebble.addEventListener('ready', function () { if (!active && !task) fetchQuick(false); });
Pebble.addEventListener('appmessage', function (event) {
  var p = event && event.payload;
  if (!p || typeof p !== 'object' || active || task) return;
  var action = 'Action' in p ? p.Action : p[keys.Action];
  var stamp = 'Ticket' in p ? p.Ticket : p[keys.Ticket];
  if (action === 0) return fetchQuick(false);
  if (!ticket || stamp !== ticket || action !== (action | 0) || action < 1 || action > 6) return;
  if (!(offered & (1 << (action - 1)))) return stop(DENIED);
  if (action === 6) {
    clearTask();
    task = {action: 6};
    return fetchQuick(false);
  }
  if (!offer || Date.now() >= expiry || Date.now() < expiry - 70000) return stop(DENIED);
  var selected = offer;
  clearTask();
  task = { action: action, ticket: selected, checks: 0, until: Date.now() + (action === 2 ? 96000 : 48000) };
  fetchQuick(true);
});
