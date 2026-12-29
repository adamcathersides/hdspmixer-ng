// SPDX-License-Identifier: GPL-2.0-or-later
// The mixer in a browser. It speaks as the window does (src/ipc/messages.h) and can do the
// same. Here is the mixer itself; menus.js has the menus, pages.js the settings.
'use strict';

const kMaxSend = 2;       // +6 dB
const kCurve = Math.expm1(3);
const kDragStart = 6;     // pixels, until it is no swipe

const $ = selector => document.querySelector(selector);
const kRowsArea = $('#rows'), kPanel = $('#panel'), kTalk = $('#talk');
const kLevel = $('#level'), kSnapshot = $('#snapshot');

// What this browser shows, by the names in the window's Look.
const kMeterLook = { meterShows: 'both', meterRange: 60, meterFall: 'fast', meterHold: 1.5, overHold: 'click', overSamples: 1,
                     peakReadout: true, meterSegments: false, meterRmsPlus3: false };
const look = { theme: 'window', sizing: 'traditional', zoom: 100, faderDoubleClick: true, perStripOutputs: false, viewButtons: false,
               inputsPostFader: false, playbacksPostFader: false, ...kMeterLook,
               ...(localStorage.segments && { meterSegments: true }), // of 1.1.0
               ...JSON.parse(localStorage.look ?? '{}') };
function setLook(changes) {
  Object.assign(look, changes);
  localStorage.look = JSON.stringify(look);
  localStorage.removeItem('segments');
  if ('theme' in changes)
    useTheme();
  if (state)
    build();
}
const pageZoom = () => look.sizing === 'zoom' ? look.zoom / 100 : 1;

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

// --- Which output each strip shows, and what is hidden: of no concern to the service

const keyOf = (row, ch) => `${row}.${channels(row)[ch].id}`;
let stripOutputs = JSON.parse(localStorage.stripOutputs ?? '{}'); // the output's id, by strip
let stripPairs = {};      // the pair, by strip, for those that nobody has chosen
let hidden = new Set(JSON.parse(localStorage.hidden ?? '[]')); // the first of each pair
let revealed = new Set(); // rows that show them for the moment

const plays = (row, ch, pair) => value(`/${row}/${ch + 1}/send/${pair + 1}/level`) > 0;
// As in MixerClient::placeStrips: its own output, or else one that it plays to
function shownPair(row, ch) {
  if (!look.perStripOutputs || row === 'output')
    return mix;
  if (isLinked(row, ch))
    ch &= ~1;
  const key = keyOf(row, ch), chosen = channels('output').findIndex(({ id }) => id === stripOutputs[key]);
  if (chosen >= 0)
    return chosen >> 1;
  if (stripPairs[key] < pairs())
    return stripPairs[key];
  const main = state.roles.main - 1, silent = main >= 0 ? state.roles.speakerB - 1 : -1;
  let own = Math.min(ch >> 1, pairs() - 1);
  if (own === silent)
    own = main;
  let found = own;
  if (!plays(row, ch, own)) {
    const played = [...Array(pairs()).keys()].find(pair => pair !== silent && plays(row, ch, pair));
    found = played ?? (silent >= 0 && plays(row, ch, silent) ? main : own);
  }
  return stripPairs[key] = found;
}
function showPair(row, ch, pair) {
  if (!look.perStripOutputs)
    return choose(pair);
  for (const one of isLinked(row, ch) ? [ch & ~1, ch | 1] : [ch])
    stripOutputs[keyOf(row, one)] = channels('output')[2 * pair].id;
  localStorage.stripOutputs = JSON.stringify(stripOutputs);
  build();
}
const pairCount = row => channels(row).length + 1 >> 1;
function hiddenPairs(row) {
  const all = [...Array(pairCount(row)).keys()].filter(pair => hidden.has(keyOf(row, 2 * pair)) && !(row === 'output' && pair === mix));
  return all.length === pairCount(row) ? all.slice(1) : all;
}
const isHidden = (row, pair) => hiddenPairs(row).includes(pair);
const canHide = (row, pair) => pairCount(row) - hiddenPairs(row).length > 1 && !isHidden(row, pair);
function hide(row, pair, on) {
  if (on && row === 'output' && pair === mix)
    mix = localStorage.mix = [...Array(pairs()).keys()].filter(other => other !== pair && !isHidden(row, other))
      .sort((a, b) => Math.abs(a - pair) - Math.abs(b - pair))[0];
  hidden[on ? 'add' : 'delete'](keyOf(row, 2 * pair));
  localStorage.hidden = JSON.stringify([...hidden]);
  build();
}

// --- What is heard, as in Mixer::audible

const isSource = row => row !== 'output';
function groupMuted(row, ch) {
  const both = isLinked(row, ch) ? [ch + 1, (ch ^ 1) + 1] : [ch + 1];
  return (state.groups?.mute ?? []).some((strips, i) => value(`/group/mute/${i + 1}`)
    && strips.some(([r, c]) => r === row && both.includes(c)));
}
const inGroup = (kind, i, row, ch) => (state.groups[kind][i] ?? []).some(([r, c]) => r === row && c === ch + 1);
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
  if (path.endsWith('/link'))
    build();
}
function setCell(row, ch, out, gain) {
  const key = `${row}/${ch}/${out}`;
  if (!waiting.size)
    requestAnimationFrame(flush);
  waiting.set(key, { t: 'cell', row, ch: ch + 1, out: out + 1, v: gain, e: gesture });
}
const value = path => state.values[path] ?? 0;
let asked = null;         // what a cell of the matrix was asked for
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
    if (message.t === 'colors') {
      localStorage.colors = JSON.stringify(message.colors);
      return useTheme();
    }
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
// The window's theme, kept for the next time, or one of our own
function useTheme() {
  const colors = kThemes[look.theme]?.colors ?? JSON.parse(localStorage.colors ?? 'null') ?? kThemes.dark.colors;
  const root = document.documentElement.style;
  for (const [name, color] of Object.entries(colors))
    root.setProperty(`--${name}`, color);
  const [r, g, b] = [1, 3, 5].map(at => parseInt(colors.ground.slice(at, at + 2), 16));
  root.colorScheme = r + 2 * g + b > 512 ? 'light' : 'dark';
  $('meta[name=theme-color]').content = colors.ground;
}
useTheme();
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
    if (relinked)
      build();
    return checkLimit(message.c);
  }
  case 'name':
    state.names[`${message.row}/${message.ch}`] = message.v;
    return build();
  case 'roles':
    state.roles = message.roles ?? message;
    return build();
  case 'groups':
    state.groups = message;
    showGroups();
    return showDimmed();
  case 'midi':
  case 'osc':
  case 'web':
  case 'cardSettings':
    state[message.t] = message;
    return showPage(message.t);
  case 'midiLearn':
    return showLearning(message);
  case 'midiWait':
    return showWaiting(message);
  case 'status':
    state.warnings = message.warnings;
    state.card.present = message.present ?? state.card.present;
    return showWarnings();
  case 'snapshots':
    state.snapshots = message;
    return showSnapshots();
  case 'history':
    state.history = message;
    return showHistory();
  case 'error':
    notify(message.m);
  }
}

function say(title, code = '', text = '') {
  $('#message').hidden = !title;
  $('#mixer').hidden = !hadState;
  $('#mixer').inert = Boolean(title);
  if (!title)
    return;
  document.querySelectorAll('dialog[open]').forEach(dialog => dialog.close());
  notify(null);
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
    if (options.stepDb && Math.abs(by) < 1)
      options.stepDb(by);
    else
      options.put(Math.min(Math.max(options.get() + by, 0), 1));
  };
  let wheelEnd = 0, wheelTurn = 0;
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
    if (start.moving && event.shiftKey !== start.fine) // from here on, finer or not
      Object.assign(start, { x: event.clientX, y: event.clientY, from: options.get(), fine: event.shiftKey });
    const along = (options.across ? event.clientX - start.x : start.y - event.clientY) * (start.fine ? 0.1 : 1);
    const beside = options.across ? event.clientY - start.y : event.clientX - start.x;
    if (!start.moving) {
      if (Math.abs(along) < kDragStart || Math.abs(along) < Math.abs(beside))
        return;
      gesture++;
      options.begin?.();
      Object.assign(start, { moving: true, fine: event.shiftKey, from: options.get() - start.way * along / length() });
    }
    options.put(Math.min(Math.max(start.from + start.way * along / length(), 0), 1));
  });
  const length = () => {
    const { width, height } = item.getBoundingClientRect();
    return (options.across ? width : height) - options.cap * pageZoom();
  };
  for (const end of ['pointerup', 'pointercancel'])
    item.addEventListener(end, event => {
      if (event.pointerId === start?.id)
        start = null;
    });
  item.addEventListener('dblclick', () => { if (look.faderDoubleClick) options.reset?.(); });
  item.addEventListener('wheel', event => {
    if (event.ctrlKey || Math.abs(event.deltaY) <= Math.abs(event.deltaX))
      return;
    event.preventDefault();
    const now = performance.now(); // turned in one go, it is undone at once
    if (now - wheelEnd > 600) {
      gesture++;
      options.begin?.();
      wheelTurn = 0;
    }
    wheelEnd = now;
    wheelTurn -= event.deltaMode ? 100 * Math.sign(event.deltaY) : event.deltaY;
    const notches = Math.trunc(wheelTurn / 100);
    wheelTurn -= 100 * notches;
    if (notches && options.stepDb)
      options.stepDb(notches * (event.shiftKey ? 0.001 : 0.005));
    else if (notches)
      options.put(Math.min(Math.max(options.get() + notches * (event.shiftKey ? 0.002 : 0.01), 0), 1));
  }, { passive: false });
  item.addEventListener('keydown', event => {
    if (event.key === 'Home' && options.reset) {
      event.preventDefault();
      return options.reset();
    }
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
  // The keys and the wheel step in dB, of which one is a hundredth here
  options.stepDb ??= by => {
    const level = toLevel(options.get(), max), db = Math.max(toDb(level), -60) + 100 * by;
    options.put(db < -60.001 || !level && by < 0 ? 0 : toPos(Math.min(10 ** (db / 20), max), max));
  };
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
  const to = shownPair(row, ch), send = `${base}/send/${to + 1}`, tint = hue(isOutput ? pair : to);
  const level = isOutput ? `${base}/level` : `${send}/level`;
  const max = isOutput ? 1 : kMaxSend;
  const strip = element('section', 'strip', parent);
  strip.setAttribute('aria-label', name);
  strip.style.setProperty('--hue', tint);
  offersMenu(strip, (x, y) => openStripMenu(x, y, { row, ch, stereo, name, level, pan: `${send}/pan` }));
  dressStrip(strip, row, all);
  const title = element(isOutput ? 'button' : 'h2', 'name', strip, name);
  if (isOutput) {
    title.setAttribute('aria-pressed', pair === mix);
    title.setAttribute('aria-label', `Show the mix to ${name}`);
    strip.onclick = event => {
      if (pair !== mix && !event.target.closest('.fader, .meters, .level'))
        choose(pair);
    };
  } else {
    makePan(strip, send, name, stereo);
  }
  title.addEventListener('dblclick', () => rename(row, ch));
  const heard = [element('div', 'peaks', strip), element('div', 'travel', strip)];
  const options = {
    label: `Level of ${name}`, text: () => `${dbText(value(level))} dB`,
    get: () => toPos(value(level), max), begin: () => hold(level), put: pos => set(level, toLevel(pos, max), gesture),
    reset: () => { gesture++; set(level, 1, gesture); },
  };
  whenShown(level, makeFader(element('div', 'fader', heard[1]), max, options));
  addMeters(heard[1], heard[0], row, all, level);
  if (!isOutput)
    makeRoutes(heard[1], row, ch, to, level);

  const readout = element('button', 'level', strip);
  readout.onclick = () => openLevel(name, max, {
    ...options, path: level, hue: tint, level: () => value(level), set: to => set(level, to, gesture),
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
  if (!look.perStripOutputs)
    return;
  const output = element('button', 'to', strip, pairName(to));
  output.setAttribute('aria-label', `Output of ${name}: ${mixName(to)}`);
  output.onclick = event => openOutputMenu(event.clientX, event.clientY, row, ch);
}
// The groups of the strip that is pointed at in the panel
let markGroups = [];
function dressStrip(strip, row, all) {
  markGroups.push(() => strip.classList.toggle('member', Boolean(pointed)
    && all.some(ch => inGroup(pointed.kind, pointed.i, row, ch))));
}
// A strip that is off here, but plays elsewhere, says where.
function makeRoutes(parent, row, ch, to, level) {
  const mark = element('button', 'routes', parent);
  let first = 0;
  const update = () => {
    const routes = value(level) ? [] : [...Array(pairs()).keys()].filter(pair => pair !== to && plays(row, ch, pair));
    mark.hidden = !routes.length;
    if (!routes.length)
      return;
    first = routes[0];
    mark.textContent = routes.length > 1 ? `→ ${routes.length}` : `→ ${pairName(first)}`;
    mark.title = `Routed to ${routes.map(pair => pairName(pair)).join(', ')}. Click to show the mix to ${pairName(first)}.`;
  };
  mark.onclick = () => showPair(row, ch, first);
  for (let pair = 0; pair < pairs(); ++pair)
    whenShown(`/${row}/${ch + 1}/send/${pair + 1}/level`, update);
}
function dimWhenSilent(items, row, all) {
  if (isSource(row))
    dimmed.push(() => {
      const silent = !all.some(ch => isAudible(row, ch));
      items.forEach(item => item.classList.toggle('silent', silent));
    });
}
// Of a linked pair, the width: its two marks move in mirror image.
function makePan(strip, send, name, stereo) {
  const pan = `${send}/pan`, item = element('div', 'pan', strip);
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
    reset: stereo ? undefined : () => { gesture++; set(pan, 0.5, gesture); },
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
  const send = `/${row}/${ch + 1}/send/${shownPair(row, ch) + 1}`, level = isSource(row) ? `${send}/level` : `/${row}/${ch + 1}/level`;
  offersMenu(strip, (x, y) => openStripMenu(x, y, { row, ch, stereo, name, level, pan: `${send}/pan` }));
  dressStrip(strip, row, all);
  element('h2', 'name', strip, name);
  const heard = [element('div', 'peaks', strip), element('div', 'travel', strip)];
  addMeters(heard[1], heard[0], row, all, level);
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
  const make = view === 'meters' ? makeMeterStrip : makeStrip, count = channels(row).length, away = hiddenPairs(row);
  if (away.length) {
    const more = element('button', 'away', item), all = away.reduce((sum, pair) => sum + Math.min(2, count - 2 * pair), 0);
    element('span', '', more, revealed.has(row) ? 'Hide again' : `${all} hidden`);
    more.setAttribute('aria-pressed', revealed.has(row));
    more.onclick = () => {
      revealed[revealed.has(row) ? 'delete' : 'add'](row);
      build();
    };
  }
  for (let ch = 0; ch < count; ch += 2) {
    const isAway = away.includes(ch >> 1);
    if (isAway && !revealed.has(row))
      continue;
    const pair = element('div', 'pair', item), stereo = isLinked(row, ch);
    pair.style.setProperty('--hue', hue(row === 'output' ? ch >> 1 : mix));
    pair.classList.toggle('isAway', isAway);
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
function showLook() {
  $('#segments').setAttribute('aria-pressed', look.meterSegments);
  $('#inputsPostFader').setAttribute('aria-pressed', look.inputsPostFader);
  $('#playbacksPostFader').setAttribute('aria-pressed', look.playbacksPostFader);
  kRowsArea.classList.toggle('segments', look.meterSegments);
  kRowsArea.classList.toggle('noPeaks', !look.peakReadout);
  kRowsArea.classList.toggle('scaled', look.sizing === 'scaled');
  $('#mixer').style.zoom = $('#menu').style.zoom = pageZoom();
  $('#views').hidden = !look.viewButtons || view === 'matrix';
  for (const button of document.querySelectorAll('[data-row]'))
    button.setAttribute('aria-pressed', !folded[view]?.includes(button.dataset.row));
  $('#submix').setAttribute('aria-pressed', !look.perStripOutputs);
}
// The groups: a button of the faders or solos says whether they move together, one of the
// mutes mutes its group. The one that is pointed at shows its strips.
let pointed = null;
function makeGroups() {
  const kinds = [['fader', 'Faders'], ['mute', 'Mutes'], ['solo', 'Solos']];
  $('#groups div').replaceChildren(...kinds.map(([kind, title]) => {
    const line = element('p', '', null, title);
    for (let i = 0; i < 4; ++i) {
      const button = element('button', kind, line, i + 1), path = `/group/${kind}/${i + 1}`;
      button.setAttribute('aria-label', `${title} ${i + 1}`);
      button.dataset.group = `${kind} ${i}`;
      button.onclick = () => set(path, value(path) ? 0 : 1);
      whenShown(path, () => button.setAttribute('aria-pressed', Boolean(value(path))));
      offersLearn(button, path);
      const point = to => {
        pointed = to;
        markGroups.forEach(update => update());
      };
      button.onpointerenter = button.onfocus = () => point({ kind, i });
      button.onpointerleave = button.onblur = () => point(null);
    }
    return line;
  }));
}
function showGroups() {
  for (const button of document.querySelectorAll('[data-group]')) {
    const [kind, i] = button.dataset.group.split(' '), filled = state.groups[kind][i].length > 0;
    button.classList.toggle('empty', !filled);
    button.title = filled ? '' : 'Empty. Open the menu of a strip to assign it to this group.';
  }
  markGroups.forEach(update => update());
}
function makePanelLevel(button, path, label) {
  offersLearn(button, path);
  const change = to => set(path, to, gesture);
  button.onclick = () => openLevel(label, 1, {
    label, path, hue: hue(mix), level: () => value(path), set: change, text: () => `${dbText(value(path))} dB`,
    get: () => toPos(value(path), 1), put: pos => change(toLevel(pos, 1)),
  });
  whenShown(path, () => { button.textContent = `${dbText(value(path))} dB`; });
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
  offersLearn(button, path);
}

// One level with larger controls. control has path, hue, level and set, besides a fader's
// options.
let levelPath = '', showLevel = null;
const typed = kLevel.querySelector('input');
// "-6", "−6,5 dB" or "off", or null
function parseLevel(text, max) {
  const plain = text.trim().toLowerCase().replace('−', '-').replace(',', '.').replace(/\s*db$/, '');
  if (/^(off|-inf|-∞)$/.test(plain))
    return 0;
  return /^[+-]?(\d+\.?\d*|\.\d+)$/.test(plain) ? Math.min(10 ** (plain / 20), max) : null;
}
function openLevel(title, max, control) {
  const fader = element('div', 'fader across');
  kLevel.style.setProperty('--hue', control.hue);
  kLevel.querySelector('.fader').replaceWith(fader);
  kLevel.querySelector('h2').textContent = title;
  const update = makeFader(fader, max, { ...control, across: true });
  showLevel = () => {
    update();
    if (document.activeElement !== typed)
      typed.value = dbText(control.level());
  };
  typed.setAttribute('aria-label', `${title} in dB`);
  typed.onchange = () => {
    const level = parseLevel(typed.value, max);
    typed.blur();
    if (level !== null) {
      gesture++;
      control.begin?.();
      control.set(level);
    }
    showLevel();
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
// L and R of a send add up to +6 dB at most, so a cell can get less than it was asked for.
function checkLimit(changes) {
  if (!asked || !changes.some(([path]) => path.startsWith(asked.send)))
    return;
  const { row, ch, out, gain } = asked, now = cellGain(row, ch, out);
  clearTimeout(asked.timer);
  asked.timer = setTimeout(() => {
    if (asked && now < gain - 1e-4)
      notify(now ? `Limited to ${dbText(now)} dB: L/R sum maximum +6 dB` : 'No headroom: L/R sum maximum +6 dB', [], 2500);
    asked = null;
  }, 200);
}
// With the mouse, a click switches a cell between 0 dB and off, and dragging moves its level.
// A finger opens the larger controls instead.
function makeCell(cell, row, ch, out) {
  const title = `${nameOf(row, ch)} → ${nameOf('output', out)}`, tint = hue(out >> 1);
  const send = `/${row}/${ch + 1}/send/${(out >> 1) + 1}`;
  let gain = null; // what is asked for, until it is answered
  const level = () => gain ?? cellGain(row, ch, out);
  const update = () => {
    const now = level();
    cell.textContent = now ? dbText(now) : '';
    cell.style.setProperty('--at', toPos(now, kMaxSend));
    cell.setAttribute('aria-label', `${title}: ${now ? `${dbText(now)} dB` : 'off'}`);
  };
  const put = to => {
    gain = Math.min(to, kMaxSend);
    setCell(row, ch, out, gain);
    clearTimeout(asked?.timer);
    asked = { send, row, ch, out, gain };
    update();
    if (kLevel.open)
      showLevel();
  };
  const begin = () => { gesture++; };
  const step = db => {
    const now = level(), to = Math.max(toDb(now), -60) + db;
    if (now || db > 0)
      put(to < -60.001 ? 0 : 10 ** (to / 20));
  };
  const answered = () => {
    if (!start)
      gain = null;
    update();
  };
  const open = () => openLevel(title, kMaxSend, {
    path: send, label: title, hue: tint, level, set: put, begin,
    text: () => `${dbText(level())} dB`, get: () => toPos(level(), kMaxSend), put: pos => put(toLevel(pos, kMaxSend)),
  });
  let start = null, moved = false, wheelEnd = 0;
  cell.style.setProperty('--hue', tint);
  whenShown(`${send}/level`, answered);
  whenShown(`${send}/pan`, answered);
  cell.onpointerdown = event => {
    moved = false;
    if (event.pointerType !== 'mouse' || event.button !== 0)
      return;
    start = { y: event.clientY, from: toPos(level(), kMaxSend) };
    cell.setPointerCapture(event.pointerId);
  };
  cell.onpointermove = event => {
    if (!start || !moved && Math.abs(event.clientY - start.y) < kDragStart)
      return;
    if (!moved)
      begin();
    moved = true;
    put(toLevel(start.from + (start.y - event.clientY) / (event.shiftKey ? 2000 : 200), kMaxSend));
  };
  cell.onpointerup = cell.onpointercancel = () => { start = null; };
  cell.onclick = event => {
    if (moved)
      return;
    if (event.pointerType === 'touch' || event.pointerType === 'pen')
      return open();
    begin();
    put(level() ? 0 : 1);
  };
  // Only one that is on: the others are in the way of scrolling.
  cell.addEventListener('wheel', event => {
    if (event.ctrlKey || !level() || Math.abs(event.deltaY) <= Math.abs(event.deltaX))
      return;
    event.preventDefault();
    if (performance.now() - wheelEnd > 600)
      begin();
    wheelEnd = performance.now();
    step(-Math.sign(event.deltaY) * (event.shiftKey ? 0.1 : 0.5));
  }, { passive: false });
  cell.onkeydown = event => {
    if (event.ctrlKey || event.altKey || event.metaKey)
      return;
    const way = { ArrowUp: [-1, 0], ArrowDown: [1, 0], ArrowLeft: [0, -1], ArrowRight: [0, 1] }[event.key];
    if (way) {
      const line = cell.parentElement.parentElement, lines = [...line.parentElement.children].filter(one => one.querySelector('button'));
      const column = [...line.children].indexOf(cell.parentElement) + way[1];
      lines[lines.indexOf(line) + way[0]]?.children[column]?.querySelector('button')?.focus();
    } else if (/^[0-9+−-]$/.test(event.key) || event.key === 'F2') {
      open();
      if (event.key !== 'F2')
        typed.value = event.key;
      typed.focus();
      if (event.key === 'F2')
        typed.select();
    } else if (event.key === 'PageUp' || event.key === 'PageDown') {
      begin();
      step(event.key === 'PageUp' ? 3 : -3);
    } else if (event.key === 'Delete') {
      begin();
      put(0);
    } else {
      return;
    }
    event.preventDefault();
    event.stopPropagation(); // 1 to 3 are for the rows otherwise
  };
  offersMenu(cell, (x, y) => openMenu(x, y, title, [{ text: 'Set level…', act: open },
    ...learnEntries([{ path: `${send}/level`, text: 'Learn MIDI for the fader',
                       also: isLinked(row, ch) && `/${row}/${(ch ^ 1) + 1}/send/${(out >> 1) + 1}/level` }])]));
}
function buildMatrix() {
  const table = $('#matrix table');
  const head = element('tr', '', element('thead', '', table)), gone = hiddenPairs('output');
  const outputs = channels('output').map((_, out) => out).filter(out => !gone.includes(out >> 1));
  element('td', '', head);
  const heads = outputs.map(out => {
    const title = element('th', '', head, nameOf('output', out));
    title.style.setProperty('--hue', hue(out >> 1));
    return title;
  });
  const body = element('tbody', '', table);
  for (const row of ['input', 'playback']) {
    const away = hiddenPairs(row), count = channels(row).length;
    const missing = away.reduce((sum, pair) => sum + Math.min(2, count - 2 * pair), 0);
    element('th', '', element('tr', 'part', body), kTitles[row] + (missing ? `, ${missing} hidden` : ''));
    channels(row).forEach((_, ch) => {
      if (away.includes(ch >> 1))
        return;
      const line = element('tr', '', body), name = element('th', '', line, nameOf(row, ch));
      dimWhenSilent([line], row, [ch]);
      name.ondblclick = () => rename(row, ch);
      outputs.forEach((out, i) => {
        const cell = element('button', '', element('td', '', line));
        makeCell(cell, row, ch, out);
        cell.onpointerenter = cell.onfocus = () => heads[i].classList.add('here');
        cell.onpointerleave = cell.onblur = () => heads[i].classList.remove('here');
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
    const gain = meter.gain(), over = levels.getUint8(8 * n + meter.index);
    const peak = gain * levels.getFloat32(4 * meter.index, true);
    meter.peak = Math.max(meter.peak, peak);
    meter.top = Math.max(meter.top, peak);
    meter.rms = gain * levels.getFloat32(4 * (n + meter.index), true);
    if (over && over >= look.overSamples) {
      meter.over = true;
      meter.overAt = performance.now();
    }
  }
}
const fraction = (level, more = 0) => level > 0 ? Math.min(Math.max(1 + (toDb(level) + more) / look.meterRange, 0), 1) : 0;
const kFalls = { slow: 8.3, medium: 15, fast: 23.7 }; // dB per second

let tops = [];            // highest peak and over of each channel since the last reset, by index
function clearHeld() {
  tops = [];
  for (const meter of meters)
    Object.assign(meter, { top: 0, over: false, held: 0 });
}
function clearOvers() {
  tops.forEach(top => { top.over = false; });
  meters.forEach(meter => { meter.over = false; });
}
function addMeters(travel, peaks, row, all, level) {
  const isPost = isSource(row) && look[`${row}sPostFader`];
  const both = element('div', 'meters', travel);
  both.title = peaks.title = 'Reset peaks and overs';
  both.onclick = peaks.onclick = clearHeld;
  for (const ch of all) {
    const item = element('div', 'meter', both), number = element('span', '', peaks);
    const index = ch + (row === 'input' ? 0 : channels('input').length)
      + (row === 'output' ? channels('playback').length : 0);
    const own = level.replace(/\d+/, ch + 1), gain = () => isPost ? (isAudible(row, ch) ? value(own) : 0) : 1;
    const meter = { gain, item, number, index, peak: 0, rms: 0, bar: 0, held: 0, heldAt: 0, top: 0, over: false,
                    ...tops[index], hasRms: row !== 'output' || state.card.outputRms !== false,
                    cover: element('b', '', item), line: element('i', '', item) };
    meter.line.hidden = true;
    meters.push(meter);
  }
}
const topText = ({ top, over }) => over ? 'Ovr' : top > 1e-5 ? dbText(Math.min(top, 1)) : '−∞';
// Whole segments, or as it is. A line is within the last one that is lit.
const kSegment = 4;       // pixels, with the gap; as in mixer.css
function inSteps(meter, part, less = 0) {
  if (!look.meterSegments || !part)
    return part;
  meter.length ??= meter.item.clientHeight;
  const steps = Math.round(part * Math.floor((meter.length + 1) / kSegment));
  return meter.length ? Math.min(Math.max(steps - less, 0) * kSegment / meter.length, 1) : 0;
}
addEventListener('resize', () => meters.forEach(meter => { delete meter.length; }));
let lastFrame = 0;
function drawMeters(now) {
  const { meterShows: shows, meterHold: hold, overHold } = look, more = look.meterRmsPlus3 ? 3 : 0;
  const fall = Math.min(now - lastFrame, 100) / 1000 * kFalls[look.meterFall] / look.meterRange;
  let someOver = false;
  lastFrame = now;
  for (const meter of meters) {
    const peak = fraction(meter.peak), isPeak = shows === 'peak' || !meter.hasRms;
    const bar = Math.max(isPeak ? peak : fraction(meter.rms, more), meter.bar - fall);
    if (overHold === '3' && meter.over && now - meter.overAt > 3000)
      meter.over = false;
    someOver ||= meter.over;
    if (peak >= meter.held) {
      meter.heldAt = now;
      meter.held = peak;
    } else if (hold >= 0 && now - meter.heldAt > 1000 * hold) {
      meter.held = Math.max(peak, meter.held - fall);
    }
    meter.peak = 0;
    const drawnBar = inSteps(meter, bar), drawnLine = inSteps(meter, meter.held, 1);
    if (drawnBar !== meter.drawnBar)
      meter.cover.style.transform = `scaleY(${1 - drawnBar})`;
    if (drawnLine !== meter.drawnLine) {
      meter.line.hidden = !meter.held || shows === 'rms' || shows === 'peak' && !hold;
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
  $('#clearOvers').hidden = !someOver && !tops.some(top => top?.over);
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
  markGroups = [];
  pointed = null;
  for (const { index, top, over, overAt } of meters)
    tops[index] = { top, over, overAt };
  meters = [];
  const { scrollLeft, scrollTop } = kRowsArea;
  kRowsArea.replaceChildren();
  $('#matrix table').replaceChildren();
  if (mix >= pairs())
    mix = 0;
  kRowsArea.hidden = view === 'matrix';
  $('#matrix').hidden = view !== 'matrix';
  kRowsArea.classList.toggle('large', view === 'meters');
  kRowsArea.style.setProperty('--pairs', Math.max(...Object.keys(kRows).map(row => pairCount(row) - (revealed.has(row) ? 0 : hiddenPairs(row).length)), 1));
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
  const { main, speakerB, talkInput } = state.roles;
  $('#monitor').hidden = $('#dimLevel').hidden = !main;
  $('#noMain').hidden = Boolean(main);
  $('#speakerB').hidden = !speakerB;
  kTalk.disabled = !main || !talkInput;
  $('#talkLevel').hidden = kTalk.disabled;
  makePanelLevel($('#dimLevel button'), '/master/dimLevel', 'Dim level');
  makePanelLevel($('#talkLevel button'), '/talkback/level', 'Talk level');
  offersLearn(kTalk, '/talkback/on');
  offersLearn($('#undo'), '/undo');
  offersLearn($('#redo'), '/redo');
  makeGroups();
  showGroups();
  dimmed.push(() => {
    const count = ['input', 'playback'].reduce((sum, row) => sum + channels(row).filter((_, ch) => isSoloed(row, ch)).length, 0);
    $('#clearSolos').hidden = !count;
    $('#clearSolos').textContent = count === 1 ? 'Clear solo' : `Clear ${count} solos`;
  });
  whenShown('/talkback/on', () => {
    kTalk.setAttribute('aria-pressed', Boolean(value('/talkback/on')));
    if (!value('/talkback/on'))
      talking = null; // the service has ended it
  });
  showDimmed();
  showPanel();
  showLook();
  showPage();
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
    const path = `/snapshot/${slot}`;
    offersMenu(item, (x, y) => openMenu(x, y, name, [
      filled && { text: 'Recall', act: () => act(slot, 'recall') }, { text: 'Store, rename or clear…', act: () => openSnapshot(slot) },
      ...learnEntries([{ path: `${path}/recall`, text: 'Learn MIDI to recall' }, { path: `${path}/store`, text: 'Learn MIDI to store' }])]));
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
    button.disabled = !filled && button.dataset.do === 'rename'; // it may have a mix for another sample rate
    button.onclick = async () => {
      const what = button.dataset.do;
      kSnapshot.close();
      if (what === 'rename') {
        const title = await ask('Name of the snapshot', name);
        if (title !== null)
          act(slot, what, { name: title });
      } else if (!filled || await (what === 'store' ? ask(`Replace “${name}” with the present mix?`, undefined, '', 'Store')
                                                    : ask(`Clear “${name}”?`, undefined, '', 'Clear'))) {
        act(slot, what);
      }
    };
  }
  if (!kSnapshot.open)
    kSnapshot.showModal();
}
