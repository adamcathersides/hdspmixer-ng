// SPDX-License-Identifier: GPL-2.0-or-later
// The mixer in a browser. Speaks as the window does (src/ipc/messages.h); the service
// decides what a browser may do.
'use strict';

const kMaxSend = 2;       // +6 dB
const kCurve = Math.expm1(3);
const kDragStart = 6;     // pixels, until it is no swipe
const kMeterRange = 60;   // dB
const kFall = 23.7;       // dB per second
const kHoldMs = 1500;

const $ = selector => document.querySelector(selector);
const kRowsArea = $('#rows'), kPanel = $('#panel'), kTalk = $('#talk');
const kLevel = $('#level'), kSnapshot = $('#snapshot');

let state = null;         // as the service told it, kept up to date
let mix = Number(localStorage.mix ?? 0); // the output pair
let view = ['matrix', 'meters'].includes(localStorage.view) ? localStorage.view : 'mixer';
// What is folded away: rows for each view, as a phone has room for three rows of meters
// but hardly of faders. And the control room.
const kLow = Math.min(innerWidth, innerHeight) < 600;
const folded = { mixer: kLow ? ['playback', 'output'] : [], meters: [], panel: innerWidth < 1000,
                 ...JSON.parse(localStorage.folded ?? '{}') };
let shown = {};           // functions, by path, that show a value
let dimmed = [];          // functions that show what mutes and solos do
let meters = [];          // of the strips in view

// --- Levels and names

const toPos = (level, max) => Math.log1p(Math.min(level / max, 1) * kCurve) / 3;
const toLevel = (pos, max) => max * Math.expm1(3 * Math.min(Math.max(pos, 0), 1)) / kCurve;
const toDb = level => 20 * Math.log10(level);
const dbText = level => {
  const db = toDb(level);
  return db < -99 ? 'off' : (db > 0.05 ? '+' : db < -0.05 ? '−' : '') + Math.abs(db).toFixed(1);
};
const panText = pan => {
  const side = Math.round((pan - 0.5) * 200);
  return side === 0 ? 'Centre' : side < 0 ? `Left ${-side}` : `Right ${side}`;
};
const kHues = 13;         // of a theme, one for each output pair, over and over
const hue = pair => `var(--hue${pair % kHues})`;
const kRows = { input: 'inputs', playback: 'playbacks', output: 'outputs' };
const kTitles = { input: 'Inputs', playback: 'Playback', output: 'Outputs' };
const channels = row => state.layout[kRows[row]];
const nameOf = (row, ch) => state.names[`${row}/${ch + 1}`] ?? channels(row)[ch].name;
const pairs = () => channels('output').length >> 1;
const isLinked = (row, ch) => Boolean(value(`/${row}/${ch + 1}/link`)) && (ch ^ 1) < channels(row).length;

// "Main" for "Main L" and "Main R", "AN 1+2" for "AN 1" and "AN 2"
function pairName(pair, row = 'output') {
  const a = nameOf(row, 2 * pair), b = nameOf(row, 2 * pair + 1);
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

// --- What is heard, as in Mixer::audible

const isSource = row => row !== 'output';
function groupMuted(row, ch) {
  const both = isLinked(row, ch) ? [ch + 1, (ch ^ 1) + 1] : [ch + 1];
  return (state.groups?.mute ?? []).some((strips, i) => value(`/group/mute/${i + 1}`)
    && strips.some(([r, c]) => r === row && both.includes(c)));
}
const isMuted = (row, ch) => Boolean(value(`/${row}/${ch + 1}/mute`));
const isSoloed = (row, ch) => Boolean(value(`/${row}/${ch + 1}/solo`));
const anySolo = () => ['input', 'playback'].some(row => channels(row).some((_, ch) => isSoloed(row, ch)));
function isAudible(row, ch) {
  const mute = isMuted(row, ch) || groupMuted(row, ch), solo = isSoloed(row, ch), solos = value('/master/solo');
  return !(value('/master/mute') && mute && !(solo && solos)) && !(solos && anySolo() && !solo);
}
let dimPending = false;
function showDimmed() {
  if (dimPending)
    return;
  dimPending = true;
  requestAnimationFrame(() => {
    dimPending = false;
    if (!state)
      return;
    kRowsArea.classList.toggle('mutesOff', !value('/master/mute'));
    kRowsArea.classList.toggle('solosOff', !value('/master/solo'));
    dimmed.forEach(update => update());
  });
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
  if (/mute|solo/.test(path))
    showDimmed();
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
    const message = JSON.parse(data);
    if (message.t === 'colors')
      return useColors(localStorage.colors = JSON.stringify(message.colors));
    if (hadState && !known)
      return location.reload(); // the service may be another version, with another page
    known = true;
    receive(message);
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
// Those of the window's theme, kept for the next time
function useColors(json) {
  const colors = JSON.parse(json), root = document.documentElement.style;
  for (const [name, color] of Object.entries(colors))
    root.setProperty(`--${name}`, color);
  const [r, g, b] = [1, 3, 5].map(at => parseInt(colors.ground.slice(at, at + 2), 16));
  root.colorScheme = r + 2 * g + b > 512 ? 'light' : 'dark';
  $('meta[name=theme-color]').content = colors.ground;
}
if (localStorage.colors)
  useColors(localStorage.colors);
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
  case 'changed': {
    let relinked = false;
    for (const [path, now] of message.c) {
      if (message.ack < (sent.get(path) ?? 0))
        continue; // we have changed it since
      state.values[path] = now;
      relinked ||= path.endsWith('/link');
      show(path);
    }
    return relinked && build();
  }
  case 'name':
    state.names[`${message.row}/${message.ch}`] = message.v;
    return build();
  case 'roles':
    state.roles = message.roles ?? message;
    return build();
  case 'groups':
    state.groups = message;
    return showDimmed();
  case 'status':
    state.warnings = message.warnings;
    state.card.present = message.present;
    return showWarnings();
  case 'snapshots':
    state.snapshots = message;
    return showSnapshots();
  case 'history':
    state.history = message;
    return showHistory();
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
  kSnapshot.close();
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
// put for the position, text, across if it goes sideways, and turned(event) if it then goes
// the other way.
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
    start = { id: event.pointerId, x: event.clientX, y: event.clientY, moving: false,
              way: options.turned?.(event) ? -1 : 1 };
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
      Object.assign(start, { moving: true, from: options.get() - start.way * along / length() });
    }
    options.put(Math.min(Math.max(start.from + start.way * along / length(), 0), 1));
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

// One channel, or both of a linked pair: the service moves the second one along.
function makeStrip(parent, row, ch, stereo) {
  const isOutput = row === 'output', base = `/${row}/${ch + 1}`, pair = ch >> 1;
  const name = stereo ? pairName(pair, row) : nameOf(row, ch), all = stereo ? [ch, ch + 1] : [ch];
  const level = isOutput ? `${base}/level` : `${base}/send/${mix + 1}/level`;
  const max = isOutput ? 1 : kMaxSend;
  const strip = element('section', 'strip', parent);
  strip.setAttribute('aria-label', name);
  const title = element(isOutput ? 'button' : 'h2', 'name', strip, name);
  if (isOutput) {
    title.setAttribute('aria-pressed', pair === mix);
    title.setAttribute('aria-label', `Show the mix to ${name}`);
    strip.onclick = event => {
      if (pair !== mix && !event.target.closest('.fader, .meters, .level'))
        choose(pair);
    };
  } else {
    makePan(strip, base, name, stereo);
  }
  const heard = [element('div', 'peaks', strip), element('div', 'travel', strip)];
  const options = {
    label: `Level of ${name}`, text: () => `${dbText(value(level))} dB`,
    get: () => toPos(value(level), max), begin: () => hold(level), put: pos => set(level, toLevel(pos, max), gesture),
  };
  whenShown(level, makeFader(element('div', 'fader', heard[1]), max, options));
  addMeters(heard[1], heard[0], row, all);

  const readout = element('button', 'level', strip);
  readout.onclick = () => openLevel(name, max, {
    ...options, path: level, hue: hue(isOutput ? pair : mix), level: () => value(level), set: to => set(level, to, gesture),
  });
  whenShown(level, () => { readout.textContent = dbText(value(level)); });
  if (isOutput) {
    const role = ch % 2 && !stereo ? '' : roleOf(pair);
    element('p', 'role', strip, role.replace('Speaker ', '').replace('Phones', 'Ph'));
    return;
  }
  const switches = element('div', 'switches', strip);
  for (const [kind, letter, label] of [['mute', 'M', 'Mute'], ['solo', 'S', 'Solo']]) {
    const button = element('button', '', switches, letter), paths = all.map(one => `/${row}/${one + 1}/${kind}`);
    const isOn = () => paths.some(path => value(path));
    button.dataset.kind = kind;
    button.setAttribute('aria-label', `${label} ${name}`);
    button.onclick = () => set(paths[0], isOn() ? 0 : 1);
    for (const path of paths)
      whenShown(path, () => button.setAttribute('aria-pressed', isOn()));
    if (kind === 'mute')
      dimmed.push(() => button.classList.toggle('byGroup', groupMuted(row, ch)));
  }
  dimWhenSilent(heard, row, all);
}
function dimWhenSilent(items, row, all) {
  if (isSource(row))
    dimmed.push(() => {
      const silent = !all.some(ch => isAudible(row, ch));
      items.forEach(item => item.classList.toggle('silent', silent));
    });
}
// Of a linked pair, the width: its two marks move in mirror image.
function makePan(strip, base, name, stereo) {
  const pan = `${base}/send/${mix + 1}/pan`, item = element('div', 'pan', strip);
  const other = stereo ? pan.replace(/\d+/, n => Number(n) + 1) : pan;
  if (stereo) {
    element('b', '', item);
    const partner = element('i', 'partner', item);
    const showPartner = () => {
      item.style.setProperty('--to', value(other));
      partner.style.setProperty('--at', value(other));
    };
    whenShown(other, showPartner);
  }
  element('i', '', item);
  whenShown(pan, makeDraggable(item, {
    label: `${stereo ? 'Stereo width' : 'Pan'} of ${name}`, across: true, cap: 12,
    text: () => stereo ? `${panText(value(pan))} and ${panText(value(other))}` : panText(value(pan)),
    get: () => value(pan), begin: () => hold(pan),
    put: pos => set(pan, Math.abs(pos - 0.5) < 0.02 ? 0.5 : pos, gesture),
    turned: event => {
      const at = (event.clientX - item.getBoundingClientRect().left) / item.clientWidth;
      return stereo && Math.abs(at - value(other)) < Math.abs(at - value(pan));
    },
  }));
}
// Only the name and large meters
function makeMeterStrip(parent, row, ch, stereo) {
  const all = stereo ? [ch, ch + 1] : [ch], strip = element('section', 'strip', parent);
  const name = stereo ? pairName(ch >> 1, row) : nameOf(row, ch);
  strip.setAttribute('aria-label', name);
  element('h2', 'name', strip, name);
  const heard = [element('div', 'peaks', strip), element('div', 'travel', strip)];
  addMeters(heard[1], heard[0], row, all);
  const marks = element('div', 'marks', strip);
  if (!isSource(row))
    return;
  const mute = element('b', 'mute', marks, 'M'), solo = element('b', 'solo', marks, 'S');
  dimmed.push(() => {
    const muted = all.some(one => isMuted(row, one));
    mute.hidden = !muted && !groupMuted(row, ch);
    mute.classList.toggle('byGroup', !muted);
    solo.hidden = !all.some(one => isSoloed(row, one));
  });
  dimWhenSilent(heard, row, all);
}

// All inputs, playbacks or outputs, with a title that folds them away
function makeRow(row) {
  const isFolded = folded[view].includes(row), item = element('section', `row ${row}`, kRowsArea);
  item.classList.toggle('folded', isFolded);
  const title = element('button', 'title', item);
  element('span', '', title, kTitles[row]);
  title.setAttribute('aria-expanded', !isFolded);
  title.onclick = () => foldRow(row);
  if (isFolded)
    return;
  const make = view === 'meters' ? makeMeterStrip : makeStrip, count = channels(row).length;
  for (let ch = 0; ch < count; ch += 2) {
    const pair = element('div', 'pair', item), stereo = isLinked(row, ch);
    pair.style.setProperty('--hue', hue(row === 'output' ? ch >> 1 : mix));
    pair.classList.toggle('selected', view === 'mixer' && row === 'output' && ch >> 1 === mix);
    make(pair, row, ch, stereo);
    if (!stereo && ch + 1 < count)
      make(pair, row, ch + 1, false);
  }
}
function foldRow(row) {
  const rows = folded[view];
  folded[view] = rows.includes(row) ? rows.filter(other => other !== row) : [...rows, row];
  localStorage.folded = JSON.stringify(folded);
  build();
  kRowsArea.querySelector(`.${row} .title`).focus({ preventScroll: true });
}
function foldPanel() {
  folded.panel = !folded.panel;
  localStorage.folded = JSON.stringify(folded);
  showPanel();
}
function showPanel() {
  kPanel.classList.toggle('folded', folded.panel);
  $('#panelTitle').setAttribute('aria-expanded', !folded.panel);
}
function showSegments() {
  $('#segments').setAttribute('aria-pressed', segmented);
  kRowsArea.classList.toggle('segments', segmented);
}
// What is on, for when the panel is folded
function showLights() {
  const on = [['dim', 'Dim'], ['mono', 'Mono'], ['speakerB', 'B']].filter(([path]) => value(`/master/${path}`));
  $('#lights').replaceChildren(...on.map(([, text]) => element('i', '', null, text)));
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
  const levels = new DataView(data);
  for (const meter of meters) {
    if (meter.index >= n)
      continue;
    const peak = levels.getFloat32(4 * meter.index, true);
    meter.peak = Math.max(meter.peak, peak);
    meter.top = Math.max(meter.top, peak);
    meter.rms = levels.getFloat32(4 * (n + meter.index), true);
    meter.over ||= Boolean(levels.getUint8(8 * n + meter.index));
  }
}
const fraction = level => level > 0 ? Math.min(Math.max(1 + toDb(level) / kMeterRange, 0), 1) : 0;

let tops = [];            // highest peak and over of each channel since the last reset, by index
function addMeters(travel, peaks, row, all) {
  const both = element('div', 'meters', travel);
  both.title = peaks.title = 'Reset peaks and overs';
  both.onclick = peaks.onclick = () => {
    tops = [];
    for (const meter of meters)
      Object.assign(meter, { top: 0, over: false, held: 0 });
  };
  for (const ch of all) {
    const item = element('div', 'meter', both), number = element('span', '', peaks);
    const index = ch + (row === 'input' ? 0 : channels('input').length)
      + (row === 'output' ? channels('playback').length : 0);
    const meter = { item, number, index, peak: 0, rms: 0, bar: 0, held: 0, heldAt: 0, top: 0, over: false,
                    ...tops[index], hasRms: row !== 'output' || state.card.outputRms !== false,
                    cover: element('b', '', item), line: element('i', '', item) };
    meter.line.hidden = true;
    meters.push(meter);
  }
}
const topText = ({ top, over }) => over ? 'Ovr' : top > 1e-5 ? dbText(Math.min(top, 1)) : '−∞';
// Whole segments, or as it is. A line is within the last one that is lit.
const kSegment = 4;       // pixels, with the gap; as in mixer.css
let segmented = Boolean(localStorage.segments);
function inSteps(meter, part, less = 0) {
  if (!segmented || !part)
    return part;
  meter.length ??= meter.item.clientHeight;
  const steps = Math.round(part * Math.floor((meter.length + 1) / kSegment));
  return meter.length ? Math.min(Math.max(steps - less, 0) * kSegment / meter.length, 1) : 0;
}
addEventListener('resize', () => meters.forEach(meter => { delete meter.length; }));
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
    const drawnBar = inSteps(meter, bar), drawnLine = inSteps(meter, meter.held, 1);
    if (drawnBar !== meter.drawnBar)
      meter.cover.style.transform = `scaleY(${1 - drawnBar})`;
    if (drawnLine !== meter.drawnLine) {
      meter.line.hidden = !meter.held;
      meter.line.style.transform = `translateY(${-100 * drawnLine}%)`;
    }
    Object.assign(meter, { drawnBar, drawnLine });
    if (meter.top !== meter.shownTop || meter.over !== meter.shownOver) {
      meter.number.textContent = topText(meter);
      for (const item of [meter.item, meter.number])
        item.classList.toggle('over', meter.over);
      meter.shownTop = meter.top;
      meter.shownOver = meter.over;
    }
    meter.bar = bar;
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

// Anew, for another layout, view, mix, name or link
function build() {
  shown = {};
  dimmed = [];
  for (const { index, top, over } of meters)
    tops[index] = { top, over };
  meters = [];
  const { scrollLeft, scrollTop } = kRowsArea;
  kRowsArea.replaceChildren();
  $('#matrix table').replaceChildren();
  if (mix >= pairs())
    mix = 0;
  kRowsArea.hidden = view === 'matrix';
  $('#matrix').hidden = view !== 'matrix';
  kRowsArea.classList.toggle('large', view === 'meters');
  kRowsArea.style.setProperty('--pairs', Math.max(...Object.keys(kRows).map(row => channels(row).length + 1 >> 1), 1));
  document.documentElement.style.setProperty('--hue', hue(mix));
  if (view === 'matrix')
    buildMatrix();
  else
    Object.keys(kRows).forEach(makeRow);
  kRowsArea.scrollTo(scrollLeft, scrollTop);

  // Those with a role first
  const order = [...Array(pairs()).keys()].sort((a, b) => !roleOf(a) - !roleOf(b) || a - b);
  $('#mix').replaceChildren(...order.map(pair => new Option(mixName(pair), pair, false, pair === mix)));
  for (const button of document.querySelectorAll('[data-view]'))
    button.setAttribute('aria-selected', button.dataset.view === view);
  for (const button of document.querySelectorAll('[data-switch]')) {
    makeSwitch(button, button.dataset.switch, button.textContent);
    whenShown(button.dataset.switch, showLights);
  }
  $('#speakerB').hidden = !state.roles.speakerB;
  kTalk.disabled = !state.roles.main || !state.roles.talkInput;
  whenShown('/talkback/on', () => {
    kTalk.setAttribute('aria-pressed', Boolean(value('/talkback/on')));
    if (!value('/talkback/on'))
      talking = null; // the service has ended it
  });
  showDimmed();
  showPanel();
  showSegments();
  showHistory();
  showWarnings();
  showSnapshots();
}
function choose(pair, newView = view) {
  mix = pair;
  view = newView;
  localStorage.mix = mix;
  localStorage.view = view;
  flush();
  build();
}
function showHistory() {
  $('#undo').disabled = !state.history.undo;
  $('#redo').disabled = !state.history.redo;
}
function showWarnings() {
  $('#warnings').hidden = !state.warnings.length;
  $('#warnings').textContent = state.warnings.join(' ');
}
const act = (slot, what, more) => send({ t: 'snapshot', slot, do: what, ...more });
function showSnapshots() {
  const { slots, active, modified } = state.snapshots;
  $('#snapshots ol').replaceChildren(...slots.map(({ name, filled }, i) => {
    const slot = i + 1, item = element('li'), main = element('button', filled ? '' : 'empty', item);
    element('small', '', main, slot);
    element('span', '', main, name);
    if (active === slot && modified)
      element('small', '', main, 'edited');
    main.setAttribute('aria-label', `${filled ? 'Recall' : 'Store'} ${name}`);
    main.setAttribute('aria-pressed', active === slot);
    main.onclick = () => act(slot, filled ? 'recall' : 'store');
    const more = element('button', 'more', item, '⋯');
    more.setAttribute('aria-label', `Store, rename or clear ${name}`);
    more.onclick = () => openSnapshot(slot);
    return item;
  }));
  if (kSnapshot.open)
    openSnapshot(snapshotSlot);
}
let snapshotSlot = 1;
function openSnapshot(slot) {
  const { name, filled } = state.snapshots.slots[slot - 1];
  snapshotSlot = slot;
  kSnapshot.querySelector('h2').textContent = name;
  for (const button of kSnapshot.querySelectorAll('[data-do]')) {
    button.disabled = !filled && button.dataset.do !== 'store';
    button.onclick = () => {
      const what = button.dataset.do;
      kSnapshot.close();
      if (what === 'rename') {
        const typed = prompt('Name of the snapshot', name);
        if (typed !== null)
          act(slot, what, { name: typed.slice(0, 100) }); // the service shortens it further
      } else if (!filled || confirm(what === 'store' ? `Replace “${name}” with the present mix?` : `Clear “${name}”?`)) {
        act(slot, what);
      }
    };
  }
  if (!kSnapshot.open)
    kSnapshot.showModal();
}

for (const button of document.querySelectorAll('[data-view]'))
  button.onclick = () => choose(mix, button.dataset.view);
$('#mix').onchange = event => choose(Number(event.target.value));
$('#undo').onclick = () => send({ t: 'undo' });
$('#redo').onclick = () => send({ t: 'redo' });
$('#panelTitle').onclick = foldPanel;
$('#segments').onclick = () => {
  segmented = !segmented;
  localStorage.segments = segmented ? 'yes' : '';
  showSegments();
};
for (const dialog of [kLevel, kSnapshot]) {
  dialog.querySelector('.close').onclick = () => dialog.close();
  dialog.addEventListener('click', event => { if (event.target === dialog) dialog.close(); });
}
// The keys of the window
addEventListener('keydown', event => {
  if (!state || event.repeat || event.ctrlKey || event.altKey || event.metaKey || $('dialog[open]')
      || event.target.matches('select'))
    return;
  const key = event.key.toLowerCase(), row = Object.keys(kRows)[Number(key) - 1];
  const toggle = other => choose(mix, view === other ? 'mixer' : other);
  if (row && view !== 'matrix')
    foldRow(row);
  else if (key === 'c')
    foldPanel();
  else if (key === 'x')
    toggle('matrix');
  else if (key === 'v')
    toggle('meters');
});
connect();
requestAnimationFrame(drawMeters);
