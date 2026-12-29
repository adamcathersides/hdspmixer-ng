// SPDX-License-Identifier: GPL-2.0-or-later
// The mixer in a browser. Speaks as the window does (src/ipc/messages.h); the service
// decides what a browser may do.
'use strict';

const kHues = ['#7ab8ff', '#c9a2ff', '#ff9f7d', '#5fd6bb', '#f29bc4', '#a9cf6a', '#e3b77a',
               '#8fb0c9', '#b4a7d6', '#7fc7d9', '#d99b9b', '#9fc3a0', '#b8b8b8'];
const kMaxSend = 2;       // +6 dB
const kCurve = Math.expm1(3);
const kDragStart = 6;     // pixels, until it is no swipe
const kMeterRange = 60;   // dB
const kFall = 23.7;       // dB per second
const kHoldMs = 1500;

const $ = selector => document.querySelector(selector);
const kStrips = $('#strips'), kLevel = $('#level'), kSnapshots = $('#snapshots'), kTalk = $('#talk');

let state = null;         // as the service told it, kept up to date
let mix = Number(localStorage.mix ?? 0); // the output pair
let tab = localStorage.tab ?? 'input';
let shown = [];           // functions, by path, that show a value
let meters = [];          // of the strips in view

// --- Levels and names

const toPos = (level, max) => Math.log1p(Math.min(level / max, 1) * kCurve) / 3;
const toLevel = (pos, max) => max * Math.expm1(3 * Math.min(Math.max(pos, 0), 1)) / kCurve;
const toDb = level => 20 * Math.log10(level);
const dbText = level => {
  const db = toDb(level);
  return db < -99 ? '−∞' : (db > 0.05 ? '+' : db < -0.05 ? '−' : '') + Math.abs(db).toFixed(1);
};
const panText = pan => {
  const side = Math.round((pan - 0.5) * 200);
  return side === 0 ? 'Centre' : side < 0 ? `Left ${-side}` : `Right ${side}`;
};
const hue = pair => kHues[pair % kHues.length];
const kRows = { input: 'inputs', playback: 'playbacks', output: 'outputs' };
const channels = row => state.layout[kRows[row]];
const nameOf = (row, ch) => state.names[`${row}/${ch + 1}`] ?? channels(row)[ch].name;
const pairs = () => channels('output').length >> 1;

// "Main" for "Main L" and "Main R", "AN 1+2" for "AN 1" and "AN 2"
function pairName(pair) {
  const a = nameOf('output', 2 * pair), b = nameOf('output', 2 * pair + 1);
  const left = a.match(/^(.*?)[\s_-]*(?:left|l)$/i), right = b.match(/^(.*?)[\s_-]*(?:right|r)$/i);
  if (left && right && left[1] && left[1] === right[1])
    return left[1];
  const one = a.match(/^(.*?)\d+$/), two = b.match(/^(.*?)(\d+)$/);
  return a === b ? a : one && two && one[1] === two[1] ? `${a}+${two[2]}` : `${a} / ${b}`;
}
function roleOf(pair) {
  const { main, speakerB, phones } = state.roles;
  return main === pair + 1 ? 'Main' : speakerB === pair + 1 ? 'Speaker B'
    : phones.includes(pair + 1) ? `Phones ${phones.indexOf(pair + 1) + 1}` : '';
}
function mixName(pair) {
  const role = roleOf(pair), name = pairName(pair);
  return !role || name.toLowerCase() === role.toLowerCase() ? name : `${role} (${name})`;
}

// --- The service

let socket = null;
let number = 0, gesture = 0;
const sent = new Map();   // the number of the last change of a control
const waiting = new Map(); // changes for the next frame

function send(message) {
  if (!state || socket.readyState !== WebSocket.OPEN)
    return 0;
  socket.send(JSON.stringify({ ...message, n: ++number, g: state.g }));
  return number;
}
function flush() {
  for (const [path, message] of waiting)
    sent.set(path, send(message));
  waiting.clear();
}
// At once here, and at most once per frame to the service
function set(path, value, e) {
  state.values[path] = value;
  if (!waiting.size)
    requestAnimationFrame(flush);
  waiting.set(path, { t: 'set', p: path, v: value, ...(e && { e }) });
  sent.set(path, Infinity);
  show(path);
}
function setCell(row, ch, out, gain) {
  const key = `${row}/${ch}/${out}`;
  if (!waiting.size)
    requestAnimationFrame(flush);
  waiting.set(key, { t: 'cell', row, ch: ch + 1, out: out + 1, v: gain, e: gesture });
}
const value = path => state.values[path] ?? 0;
function show(path) {
  shown[path]?.forEach(update => update());
  if (kLevel.open && path === levelPath)
    showLevel();
}

function connect() {
  let known = false; // it has answered
  socket = new WebSocket(`ws://${location.host}/socket`);
  socket.binaryType = 'arraybuffer';
  socket.onmessage = ({ data }) => {
    if (typeof data !== 'string')
      return readMeters(data);
    if (hadState && !known)
      return location.reload(); // the service may be another version, with another page
    known = true;
    receive(JSON.parse(data));
  };
  socket.onclose = () => {
    release();
    if (!full)
      say('Connecting…', '', 'The mixer service does not answer. This page tries again by itself.');
    state = null;
    setTimeout(connect, full ? 10000 : 1000);
    full = false;
  };
}
let hadState = false, full = false;

function receive(message) {
  switch (message.t) {
  case 'wait':
    return say('Allow this browser', message.code,
               'In the mixer window, open Settings and go to Web interface. If it shows the same code, select Allow.');
  case 'full':
    full = true;
    return say('Too many browsers', '', 'Close the mixer in another browser. This page tries again by itself.');
  case 'state':
    state = message;
    hadState = true;
    sent.clear();
    waiting.clear();
    say();
    build();
    if (state.layout.outputs.length)
      send({ t: 'meters', on: !document.hidden });
    return;
  case 'changed':
    for (const [path, now] of message.c) {
      if (message.ack < (sent.get(path) ?? 0))
        continue; // we have changed it since
      state.values[path] = now;
      show(path);
    }
    return showSwitches();
  case 'name':
    state.names[`${message.row}/${message.ch}`] = message.v;
    return build();
  case 'roles':
    state.roles = message.roles ?? message;
    return build();
  case 'status':
    state.warnings = message.warnings;
    state.card.present = message.present;
    return showWarnings();
  case 'snapshots':
    state.snapshots = message;
    return showSnapshots();
  case 'history':
    state.history = message;
    return showSwitches();
  case 'error':
    console.warn(message.m);
  }
}

function say(title, code = '', text = '') {
  $('#message').hidden = !title;
  $('#mixer').hidden = !hadState;
  $('#mixer').inert = Boolean(title);
  if (!title)
    return;
  kLevel.close();
  kSnapshots.close();
  $('#message h1').textContent = title;
  $('#message strong').textContent = code;
  $('#message p').textContent = text;
}

// --- Controls

function element(tag, className = '', parent = null, text = '') {
  const made = document.createElement(tag);
  made.className = className;
  made.textContent = text;
  parent?.append(made);
  return made;
}
function whenShown(path, update) {
  (shown[path] ??= []).push(update);
  update();
}

// Follows a finger from where the control is, and never jumps to it. options has get and
// put for the position, text, and across if it goes sideways.
function makeDraggable(item, options) {
  let start = null;
  const step = by => {
    gesture++;
    options.begin?.();
    options.put(Math.min(Math.max(options.get() + by, 0), 1));
  };
  item.tabIndex = 0;
  item.setAttribute('role', 'slider');
  item.setAttribute('aria-label', options.label);
  item.setAttribute('aria-valuemin', 0);
  item.setAttribute('aria-valuemax', 100);
  item.addEventListener('pointerdown', event => {
    if (event.button !== 0 || start)
      return;
    start = { id: event.pointerId, x: event.clientX, y: event.clientY, moving: false };
    item.setPointerCapture(event.pointerId);
  });
  item.addEventListener('pointermove', event => {
    if (event.pointerId !== start?.id)
      return;
    const along = options.across ? event.clientX - start.x : start.y - event.clientY;
    const beside = options.across ? event.clientY - start.y : event.clientX - start.x;
    if (!start.moving) {
      if (Math.abs(along) < kDragStart || Math.abs(along) < Math.abs(beside))
        return;
      gesture++;
      options.begin?.();
      Object.assign(start, { moving: true, from: options.get() - along / length() });
    }
    options.put(Math.min(Math.max(start.from + along / length(), 0), 1));
  });
  const length = () => options.across ? item.clientWidth - options.cap : item.clientHeight - options.cap;
  for (const end of ['pointerup', 'pointercancel'])
    item.addEventListener(end, event => {
      if (event.pointerId === start?.id)
        start = null;
    });
  item.addEventListener('keydown', event => {
    const by = { ArrowUp: 1, ArrowRight: 1, ArrowDown: -1, ArrowLeft: -1, PageUp: 10, PageDown: -10 }[event.key];
    if (!by)
      return;
    event.preventDefault();
    step(by / 100);
  });
  return () => {
    item.style.setProperty('--at', options.get());
    item.setAttribute('aria-valuenow', Math.round(options.get() * 100));
    item.setAttribute('aria-valuetext', options.text());
  };
}
function makeFader(item, max, options) {
  const ticks = element('div', 'ticks', item);
  for (const db of [0, -6, -12, -20, -30])
    element('i', '', ticks).style.setProperty('--at', toPos(10 ** (db / 20), max));
  element('div', 'groove', item);
  element('div', 'cap', item);
  return makeDraggable(item, { cap: options.across ? 32 : 22, ...options });
}
// The service moves the controls of a group along, but not if this one was elsewhere.
const hold = path => {
  flush();
  send({ t: 'hold', p: path, v: value(path), e: gesture });
};

function makeStrip(row, ch) {
  const isOutput = row === 'output', base = `/${row}/${ch + 1}`, name = nameOf(row, ch);
  const level = isOutput ? `${base}/level` : `${base}/send/${mix + 1}/level`;
  const pan = `${base}/send/${mix + 1}/pan`, max = isOutput ? 1 : kMaxSend;
  const color = hue(isOutput ? ch >> 1 : mix);
  const strip = element('section', 'strip', kStrips);
  strip.style.setProperty('--hue', color);
  strip.setAttribute('aria-label', name);
  element('h2', '', strip, name);

  if (!isOutput) {
    const item = element('div', 'pan', strip);
    element('i', '', item);
    whenShown(pan, makeDraggable(item, {
      label: `Pan of ${name}`, across: true, cap: 12, text: () => panText(value(pan)),
      get: () => value(pan), begin: () => hold(pan), put: pos => set(pan, Math.abs(pos - 0.5) < 0.02 ? 0.5 : pos, gesture),
    }));
  }
  const travel = element('div', 'travel', strip);
  const options = {
    label: `Level of ${name}`, text: () => `${dbText(value(level))} dB`,
    get: () => toPos(value(level), max), begin: () => hold(level), put: pos => set(level, toLevel(pos, max), gesture),
  };
  whenShown(level, makeFader(element('div', 'fader', travel), max, options));
  addMeter(element('div', 'meter', travel), row, ch);

  const readout = element('button', 'level', strip);
  readout.onclick = () => openLevel(name, max, {
    ...options, path: level, hue: color, level: () => value(level), set: to => set(level, to, gesture),
  });
  whenShown(level, () => { readout.textContent = dbText(value(level)); });
  if (isOutput)
    return;
  const switches = element('div', 'switches', strip);
  for (const [kind, letter, label] of [['mute', 'M', 'Mute'], ['solo', 'S', 'Solo']]) {
    const button = element('button', '', switches, letter);
    button.dataset.kind = kind;
    makeSwitch(button, `${base}/${kind}`, `${label} ${name}`);
  }
}
function makeSwitch(button, path, label) {
  button.setAttribute('aria-label', label);
  button.onclick = () => set(path, value(path) ? 0 : 1);
  whenShown(path, () => button.setAttribute('aria-pressed', Boolean(value(path))));
}

// One level with larger controls. control has path, hue, level and set, besides a fader's
// options.
let levelPath = '', showLevel = null;
function openLevel(title, max, control) {
  const fader = element('div', 'fader across');
  kLevel.style.setProperty('--hue', control.hue);
  kLevel.querySelector('.fader').replaceWith(fader);
  kLevel.querySelector('h2').textContent = title;
  const update = makeFader(fader, max, { ...control, across: true });
  showLevel = () => {
    update();
    kLevel.querySelector('output').textContent = `${dbText(control.level())} dB`;
  };
  levelPath = control.path;
  for (const button of kLevel.querySelectorAll('[data-step]'))
    button.onclick = () => {
      const by = Number(button.dataset.step), db = Math.max(toDb(control.level()), -60);
      gesture++;
      control.begin?.();
      control.set(by ? Math.min(10 ** ((db + by) / 20), max) : 0);
      showLevel();
    };
  showLevel();
  kLevel.showModal();
}

// --- Matrix

function cellGain(row, ch, out) {
  const send = `/${row}/${ch + 1}/send/${(out >> 1) + 1}`, pan = value(`${send}/pan`);
  return value(`${send}/level`) * (out % 2 ? pan : 1 - pan);
}
function buildMatrix() {
  const table = $('#matrix table');
  table.replaceChildren();
  const head = element('tr', '', element('thead', '', table)), outputs = channels('output');
  element('td', '', head);
  outputs.forEach((_, out) => {
    element('th', '', head, nameOf('output', out)).style.setProperty('--hue', hue(out >> 1));
  });
  const body = element('tbody', '', table);
  for (const [row, title] of [['input', 'Inputs'], ['playback', 'Playback']]) {
    element('th', '', element('tr', 'part', body), title);
    channels(row).forEach((_, ch) => {
      const line = element('tr', '', body);
      element('th', '', line, nameOf(row, ch));
      outputs.forEach((_, out) => {
        const cell = element('button', '', element('td', '', line));
        const title = `${nameOf(row, ch)} → ${nameOf('output', out)}`;
        const send = `/${row}/${ch + 1}/send/${(out >> 1) + 1}`;
        cell.style.setProperty('--hue', hue(out >> 1));
        const update = () => {
          const gain = cellGain(row, ch, out);
          cell.textContent = gain ? dbText(gain) : '';
          cell.style.setProperty('--at', toPos(gain, kMaxSend));
          cell.setAttribute('aria-label', `${title}: ${gain ? `${dbText(gain)} dB` : 'off'}`);
        };
        whenShown(`${send}/level`, update);
        whenShown(`${send}/pan`, update);
        cell.onclick = () => {
          let gain = cellGain(row, ch, out); // what is asked for, until it is answered
          const put = to => {
            gain = to;
            setCell(row, ch, out, to);
            showLevel();
          };
          openLevel(title, kMaxSend, {
            path: send, label: title, hue: hue(out >> 1), level: () => gain, set: put,
            text: () => `${dbText(gain)} dB`, get: () => toPos(gain, kMaxSend), put: pos => put(toLevel(pos, kMaxSend)),
          });
        };
      });
    });
  }
}

// --- Meters

// Peak, RMS and overs: n floats, n floats, n bytes
function readMeters(data) {
  const n = data.byteLength / 9;
  if (!state || !Number.isInteger(n))
    return;
  const view = new DataView(data);
  for (const meter of meters) {
    if (meter.index >= n)
      continue;
    meter.peak = Math.max(meter.peak, view.getFloat32(4 * meter.index, true));
    meter.rms = view.getFloat32(4 * (n + meter.index), true);
    if (view.getUint8(8 * n + meter.index))
      meter.item.classList.add('over');
  }
}
const fraction = level => level > 0 ? Math.min(Math.max(1 + toDb(level) / kMeterRange, 0), 1) : 0;

function addMeter(item, row, ch) {
  const index = ch + (row === 'input' ? 0 : channels('input').length)
    + (row === 'output' ? channels('playback').length : 0);
  const meter = { item, index, peak: 0, rms: 0, bar: 0, held: 0, heldAt: 0,
                  hasRms: row !== 'output' || state.card.outputRms !== false,
                  cover: element('b', '', item), line: element('i', '', item) };
  meter.line.hidden = true;
  item.title = 'Clear overs';
  item.onclick = () => meters.forEach(other => other.item.classList.remove('over'));
  meters.push(meter);
}
let lastFrame = 0;
function drawMeters(now) {
  const fall = Math.min(now - lastFrame, 100) / 1000 * kFall / kMeterRange;
  lastFrame = now;
  for (const meter of meters) {
    const peak = fraction(meter.peak), bar = Math.max(meter.hasRms ? fraction(meter.rms) : peak, meter.bar - fall);
    if (peak >= meter.held) {
      meter.heldAt = now;
      meter.held = peak;
    } else if (now - meter.heldAt > kHoldMs) {
      meter.held = Math.max(peak, meter.held - fall);
    }
    meter.peak = 0;
    if (bar !== meter.bar)
      meter.cover.style.transform = `scaleY(${1 - bar})`;
    if (meter.held !== meter.drawn) {
      meter.line.hidden = !meter.held;
      meter.line.style.transform = `translateY(${-100 * meter.held}%)`;
    }
    meter.bar = bar;
    meter.drawn = meter.held;
  }
  requestAnimationFrame(drawMeters);
}

// --- Talkback: only while it is held

let talking = null; // what holds it
function talk(by) {
  if (talking !== null || kTalk.disabled || !state)
    return;
  talking = by;
  set('/talkback/on', 1);
  flush();
}
function release() {
  if (talking === null)
    return;
  talking = null;
  if (!state)
    return;
  set('/talkback/on', 0);
  flush();
}
kTalk.addEventListener('pointerdown', event => {
  if (event.button !== 0)
    return;
  kTalk.setPointerCapture(event.pointerId);
  talk(event.pointerId);
});
for (const end of ['pointerup', 'pointercancel', 'lostpointercapture'])
  kTalk.addEventListener(end, event => { if (event.pointerId === talking) release(); });
kTalk.addEventListener('keydown', event => {
  if (event.key !== ' ')
    return;
  event.preventDefault();
  if (!event.repeat)
    talk('key');
});
kTalk.addEventListener('keyup', event => { if (event.key === ' ') release(); });
kTalk.addEventListener('blur', () => { if (talking === 'key') release(); });
addEventListener('blur', release);
addEventListener('pagehide', release);
addEventListener('contextmenu', event => event.preventDefault());
document.addEventListener('visibilitychange', () => {
  if (document.hidden)
    release();
  send({ t: 'meters', on: !document.hidden });
});

// --- The page

// Anew, for another layout, tab, mix or name
function build() {
  shown = {};
  meters = [];
  const at = kStrips.scrollLeft;
  kStrips.replaceChildren();
  $('#matrix table').replaceChildren();
  if (mix >= pairs())
    mix = 0;
  $('#strips').hidden = tab === 'matrix';
  $('#matrix').hidden = tab !== 'matrix';
  document.documentElement.style.setProperty('--hue', hue(mix));
  if (tab === 'matrix')
    buildMatrix();
  else
    channels(tab).forEach((_, ch) => makeStrip(tab, ch));
  kStrips.scrollLeft = at;

  // Those with a role first
  const order = [...Array(pairs()).keys()].sort((a, b) => !roleOf(a) - !roleOf(b) || a - b);
  $('#mix').replaceChildren(...order.map(pair => new Option(mixName(pair), pair, false, pair === mix)));
  $('#mixes').replaceChildren(...order.map(pair => {
    const button = element('button', '', null, mixName(pair));
    button.setAttribute('role', 'radio');
    button.setAttribute('aria-checked', pair === mix);
    button.onclick = () => choose(pair, tab);
    return button;
  }));
  $('#mixes [aria-checked=true]')?.scrollIntoView({ block: 'nearest', inline: 'nearest' });
  for (const button of document.querySelectorAll('[data-tab]'))
    button.setAttribute('aria-selected', button.dataset.tab === tab);
  for (const button of document.querySelectorAll('[data-switch]'))
    makeSwitch(button, button.dataset.switch, button.textContent);
  $('#speakerB').hidden = !state.roles.speakerB;
  kTalk.disabled = !state.roles.main || !state.roles.talkInput;
  whenShown('/talkback/on', () => {
    kTalk.setAttribute('aria-pressed', Boolean(value('/talkback/on')));
    if (!value('/talkback/on'))
      talking = null; // the service has ended it
  });
  showSwitches();
  showWarnings();
  showSnapshots();
}
function choose(pair, newTab) {
  mix = pair;
  if (tab !== newTab)
    kStrips.scrollLeft = 0;
  tab = newTab;
  localStorage.mix = mix;
  localStorage.tab = tab;
  flush();
  build();
}
function showSwitches() {
  $('#undo').disabled = !state.history.undo;
  $('#redo').disabled = !state.history.redo;
}
function showWarnings() {
  $('#warnings').hidden = !state.warnings.length;
  $('#warnings').textContent = state.warnings.join(' ');
}
function showSnapshots() {
  const { slots, active, modified } = state.snapshots;
  $('#showSnapshots').textContent = active ? slots[active - 1].name + (modified ? ' *' : '') : 'Snapshots';
  kSnapshots.querySelector('ol').replaceChildren(...slots.map(({ name, filled }, i) => {
    const slot = i + 1, item = element('li');
    const add = (text, label, enabled, action) => {
      const button = element('button', '', item, text);
      button.setAttribute('aria-label', `${label} ${name}`);
      button.disabled = !enabled;
      button.onclick = action;
      return button;
    };
    const act = (what, more) => send({ t: 'snapshot', slot, do: what, ...more });
    add(name, 'Recall', filled, () => {
      act('recall');
      kSnapshots.close();
    }).setAttribute('aria-pressed', active === slot);
    add('Store', 'Store', true, () => {
      if (!filled || confirm(`Replace “${name}” with the present mix?`))
        act('store');
    });
    add('Rename', 'Rename', filled, () => {
      const typed = prompt('Name of the snapshot', name);
      if (typed !== null)
        act('rename', { name: typed.slice(0, 100) }); // the service shortens it further
    });
    add('Clear', 'Clear', filled, () => {
      if (confirm(`Clear “${name}”?`))
        act('clear');
    });
    return item;
  }));
}

for (const button of document.querySelectorAll('[data-tab]'))
  button.onclick = () => choose(mix, button.dataset.tab);
$('#mix').onchange = event => choose(Number(event.target.value), tab);
$('#undo').onclick = () => send({ t: 'undo' });
$('#redo').onclick = () => send({ t: 'redo' });
$('#showSnapshots').onclick = () => kSnapshots.showModal();
for (const dialog of [kLevel, kSnapshots]) {
  dialog.querySelector('.close').onclick = () => dialog.close();
  dialog.addEventListener('click', event => { if (event.target === dialog) dialog.close(); });
}
connect();
requestAnimationFrame(drawMeters);
