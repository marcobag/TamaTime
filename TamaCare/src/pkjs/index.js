'use strict';

var Clay = require('@rebble/clay');
var configuration = require('./config');
var keys = require('message_keys');
var SETTINGS = 'TAMACARE_LINK';
var options = loadOptions();
var clay = new Clay(configuration(options), validateForm, { autoHandleEvents: false });
var actions = ['', 'meal', 'game', 'clean', 'medicine', 'sitter'];
var revision, offered = 0, expiry, ticket = Math.floor(Date.now() % 60000), serial = 0, active, poll, task, sending, pending;
var READY = 1, SETUP = 2, OFFLINE = 3, WORKING = 4, DONE = 5, LOST = 6, FAILED = 7,
    DENIED = 8, LAUNCH_ERROR = 9, LAUNCHED = 10, UNKNOWN = 11;
var WATCH_STATE = '00000000-0000-0000-0001-000000000007';
var TE4P = 'ea6c2440-8359-41db-b6cf-064522429ce1';

// Do not put an existing credential in Clay's HTML or reuse it on a new origin.
function validateForm() {
  var page = this;
  page.on(page.EVENTS.AFTER_BUILD, function () {
    var url = page.getItemByMessageKey('APIServerUrl').$manipulatorTarget[0];
    var id = page.getItemByMessageKey('PebbleID').$manipulatorTarget[0];
    var previous = url.value;
    function validate() {
      var target = url.value.trim().replace(/\/+$/, '');
      id.setCustomValidity(target && previous !== target && !id.value.trim()
        ? 'Incolla x-pebble-id dalle impostazioni di TE4P.' : '');
    }
    url.addEventListener('input', validate);
    id.addEventListener('input', validate);
    validate();
  });
}

function clean(url, id) {
  if (typeof url !== 'string' || typeof id !== 'string' ||
      !/^https?:\/\/(?:[a-zA-Z0-9._-]+|\[[a-fA-F0-9:.]+\])(?::\d{1,5})?(?:\/[a-zA-Z0-9_~-]+)*\/watchface$/.test(url) ||
      /\/pebble\//i.test(url) || url.length > 512 || !/^[\x21-\x7e]{1,512}$/.test(id)) {
    return {APIServerUrl: '', PebbleID: ''};
  }
  return {APIServerUrl: url, PebbleID: id};
}

function loadOptions() {
  try {
    var data = JSON.parse(localStorage.getItem(SETTINGS));
    return clean(data.APIServerUrl, data.PebbleID);
  } catch (e) { return clean(); }
}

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
  var previous = active;
  active = task = revision = null;
  offered = 0;
  if (previous && previous.abort) previous.abort();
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

function valid(d) {
  return d && typeof d === 'object' && Array.isArray(d.available) &&
    (d.active === null || typeof d.active === 'string' && d.active.length <= 16) &&
    (d.revision === null || typeof d.revision === 'string' && /^[a-f0-9]{32}$/.test(d.revision));
}

// Opening the full game can take the server away from another player.
// Check ownership both when drawing the menu and immediately before launch.
function canOpen(state) {
  return [1, 2, 4, 5].indexOf(state) === -1;
}

function show(d) {
  var state = status(d), mask = 0;
  if (d.revision && !d.active && (!state || state >= 7)) {
    for (var i = 1; i < actions.length; i++) {
      if (d.available.indexOf(actions[i]) !== -1) mask |= 1 << (i - 1);
    }
  }
  clearTask();
  revision = mask ? d.revision : null;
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
    if (version === serial && task) fetchQuick(null);
  }, delay);
}

function fetchQuick(command) {
  if (!options.APIServerUrl) return stop(SETUP);
  var xhr = new XMLHttpRequest();
  active = xhr;
  function failed() {
    if (active === xhr) stop(task && task.action === 6 ? LAUNCH_ERROR : task ? UNKNOWN : OFFLINE);
  }
  xhr.onerror = xhr.onabort = xhr.ontimeout = failed;
  xhr.onload = function () {
    if (active !== xhr) return;
    if (xhr.status !== 200) return failed();
    var d;
    try { d = JSON.parse(xhr.responseText); } catch (e) { return failed(); }
    if (!valid(d)) return failed();
    active = null;
    if (!task) return show(d);
    if (task.action === 6) return canOpen(status(d)) ? launchGame() : stop(DENIED);
    if (command && d.accepted !== true) return stop(d.accepted === false ? DENIED : UNKNOWN);
    waitForResult(d);
  };
  try {
    xhr.open(command ? 'POST' : 'GET', options.APIServerUrl + '/quick', true);
    xhr.timeout = 6000;
    xhr.setRequestHeader('x-pebble-id', options.PebbleID);
    if (command) {
      xhr.setRequestHeader('Content-Type', 'application/json');
      xhr.send(JSON.stringify(command));
    } else xhr.send();
  } catch (e) { failed(); }
}

// The built-in Watch State plugin is addressed explicitly. Never dispatch
// launch_app to an arbitrary third-party plugin. No read-apps permission needed.
function launchGame() {
  var version = serial;
  function finished(ok) {
    if (version === serial) stop(ok ? LAUNCHED : LAUNCH_ERROR);
  }
  if (typeof Pebble.invokeAction !== 'function') return finished(false);
  poll = setTimeout(function () { finished(false); }, 10000);
  try {
    Pebble.invokeAction({plugin: WATCH_STATE, action: 'launch_app', args: {uuid: TE4P}})
      .then(function (r) { finished(!!r && r.ok === true); }, function () { finished(false); });
  } catch (e) { finished(false); }
}

Pebble.addEventListener('ready', function () { if (!active && !task) fetchQuick(null); });
Pebble.addEventListener('appmessage', function (event) {
  var p = event && event.payload;
  if (!p || typeof p !== 'object' || active || task) return;
  var action = 'Action' in p ? p.Action : p[keys.Action];
  var stamp = 'Ticket' in p ? p.Ticket : p[keys.Ticket];
  if (action === 0) return fetchQuick(null);
  if (!ticket || stamp !== ticket || action !== (action | 0) || action < 1 || action > 6) return;
  if (!(offered & (1 << (action - 1)))) return stop(DENIED);
  if (action === 6) {
    clearTask();
    task = {action: 6};
    return fetchQuick(null);
  }
  if (!revision || Date.now() >= expiry || Date.now() < expiry - 70000) return stop(DENIED);
  var command = { action: actions[action], revision: revision };
  clearTask();
  task = { action: action, checks: 0, until: Date.now() + (action === 2 ? 96000 : 48000) };
  fetchQuick(command);
});

Pebble.addEventListener('showConfiguration', function () {
  clay.config = configuration(options);
  clay.meta.accountToken = clay.meta.watchToken = '';
  Pebble.openURL(clay.generateUrl());
});
Pebble.addEventListener('webviewclosed', function (event) {
  if (!event || !event.response) return;
  try {
    var raw = event.response;
    var fields = JSON.parse(raw.charAt(0) === '{' ? raw : decodeURIComponent(raw));
    var url = fields.APIServerUrl.value.trim().replace(/\/+$/, '');
    var id = fields.PebbleID.value.trim();
    if (!id && url === options.APIServerUrl) id = options.PebbleID;
    var next = clean(url, id);
    if (url && !next.APIServerUrl) return;
    localStorage.setItem(SETTINGS, JSON.stringify(next));
    var changed = options.APIServerUrl !== next.APIServerUrl || options.PebbleID !== next.PebbleID;
    options = next;
    if (changed || !task) {
      clearTask();
      fetchQuick(null);
    }
  } catch (e) { /* Leave existing options intact. */ }
});
