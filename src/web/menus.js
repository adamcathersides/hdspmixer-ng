// SPDX-License-Identifier: GPL-2.0-or-later
// What a right-click or a long press offers, and MIDI Learn. As StripMenu.qml, OutputMenu.qml
// and LearnBar.qml in the window.
'use strict';

const kMenu = $('#menu'), kNotice = $('#notice');
const kLongPress = 550;   // ms

// --- Menus

// Entries have a text and act; on if they are ticked or not; note, disabled. Or a heading, or
// a kind and members for the groups.
function openMenu(x, y, title, entries) {
  const list = kMenu.querySelector('div');
  kMenu.querySelector('h2').textContent = title;
  list.replaceChildren(...entries.filter(Boolean).map(entry => {
    if (entry.heading)
      return element('h3', '', null, entry.heading);
    if (entry.kind)
      return groupEntry(entry);
    const item = element('button', '', null, entry.text);
    if (entry.on !== undefined) {
      item.setAttribute('role', 'menuitemcheckbox');
      item.setAttribute('aria-checked', entry.on);
    }
    if (entry.note)
      element('small', '', item, entry.note);
    item.disabled = Boolean(entry.disabled);
    item.onclick = () => {
      kMenu.close();
      entry.act();
    };
    return item;
  }));
  if (!kMenu.open)
    kMenu.showModal();
  const zoom = pageZoom(), { offsetWidth: width, offsetHeight: height } = kMenu;
  kMenu.style.left = `${Math.max(4, Math.min(x / zoom, innerWidth / zoom - width - 4))}px`;
  kMenu.style.top = `${Math.max(4, Math.min(y / zoom, innerHeight / zoom - height - 4))}px`;
}
// The menu stays open for more than one of them.
function groupEntry({ kind, text, row, ch }) {
  const item = element('p', 'groups', null, text);
  for (let i = 0; i < 4; ++i) {
    const button = element('button', '', item, i + 1);
    const show = () => button.setAttribute('aria-pressed', inGroup(kind, i, row, ch));
    button.setAttribute('aria-label', `${text} ${i + 1}`);
    button.onclick = () => {
      const on = !inGroup(kind, i, row, ch);
      send({ t: 'group', kind, group: i + 1, row, ch: ch + 1, on });
      button.setAttribute('aria-pressed', on);
    };
    show();
  }
  return item;
}
kMenu.addEventListener('click', event => { if (event.target === kMenu) kMenu.close(); });
kMenu.addEventListener('keydown', event => {
  const by = { ArrowDown: 1, ArrowUp: -1 }[event.key];
  if (!by)
    return;
  event.preventDefault();
  const items = [...kMenu.querySelectorAll('button:enabled')];
  items[(items.indexOf(document.activeElement) + by + items.length) % items.length]?.focus();
});

// What has a menu: a function that opens it at a place, and gets what was pressed
const menuOf = new WeakMap();
function offersMenu(item, open) {
  menuOf.set(item, open);
}
function showMenuAt(target, x, y) {
  for (let item = target; item; item = item.parentElement)
    if (menuOf.has(item)) {
      menuOf.get(item)(x, y, target);
      return true;
    }
  return false;
}
addEventListener('contextmenu', event => {
  if (event.target.matches('input'))
    return;
  event.preventDefault();
  const box = event.target.getBoundingClientRect();
  if (!event.button && !event.clientX && !event.clientY) // from the keyboard
    showMenuAt(event.target, box.left, box.bottom);
  else if (event.pointerType !== 'touch') // see below
    showMenuAt(event.target, event.clientX, event.clientY);
});
// A finger that rests on a fader is about to move it, and one on Talk is talking.
let press = null;
const endPress = () => {
  clearTimeout(press?.timer);
  press = null;
};
addEventListener('pointerdown', event => {
  endPress();
  if (event.pointerType === 'mouse' || !event.isPrimary || event.target.closest('.fader, .pan, #talk'))
    return;
  const { target, clientX: x, clientY: y } = event;
  press = { x, y, timer: setTimeout(() => {
    press = null;
    if (!showMenuAt(target, x, y))
      return;
    const kill = event => { // letting go is no click
      event.stopPropagation();
      event.preventDefault();
    };
    addEventListener('click', kill, true);
    addEventListener('pointerup', () => setTimeout(() => removeEventListener('click', kill, true), 300), { capture: true, once: true });
  }, kLongPress) };
}, true);
addEventListener('pointermove', event => {
  if (press && Math.hypot(event.clientX - press.x, event.clientY - press.y) > kDragStart)
    endPress();
}, true);
for (const end of ['pointerup', 'pointercancel', 'scroll'])
  addEventListener(end, endPress, true);

// --- Names of what MIDI can control, as in control_names.cpp

const isLevel = path => /\/(level|dimLevel)$/.test(path);
const shapeOf = path => isLevel(path) ? 'level' : path.endsWith('/pan') ? 'pan' : path === '/talkback/on' ? 'hold'
  : /^\/snapshot|^\/(undo|redo)/.test(path) ? 'press' : 'switch';
function controlName(path) {
  const parts = path.split('/').slice(1), [first, second, third] = parts;
  const whole = {
    '/master/mute': 'Mute enable', '/master/solo': 'Solo enable', '/master/dim': 'Dim', '/master/dimLevel': 'Dim level',
    '/master/mono': 'Mono', '/master/speakerB': 'Speaker B', '/talkback/on': 'Talk', '/talkback/level': 'Talk level',
    '/undo': 'Undo', '/redo': 'Redo',
  }[path];
  if (whole)
    return whole;
  if (first === 'snapshot') {
    const name = state.snapshots.slots[second - 1]?.name, plain = `${third === 'store' ? 'Store' : 'Recall'} snapshot ${second}`;
    return !name || name === `Snapshot ${second}` ? plain : `${plain}, ${name}`;
  }
  if (first === 'group')
    return `${{ fader: 'Fader', mute: 'Mute', solo: 'Solo' }[second]} group ${third}`;
  // A number, or the channel's own name if the present sample rate has no such channel
  const known = /^\d+$/.test(second), ch = second - 1;
  if (!kRows[first])
    return path;
  let strip = !known ? second : isLinked(first, ch) || third === 'link' ? pairName(ch >> 1, first) : nameOf(first, ch);
  if (first === 'playback')
    strip = `Playback ${strip}`;
  if (third === 'send') {
    const pair = /^\d+$/.test(parts[3]) ? pairName(parts[3] - 1) : parts[3];
    return parts[4] === 'pan' ? `Pan of ${strip}, mix to ${pair}` : `${strip}, mix to ${pair}`;
  }
  return { mute: `Mute ${strip}`, solo: `Solo ${strip}`, link: `Stereo link of ${strip}`, level: `Output ${strip}` }[third] ?? path;
}
const sourceName = ({ type, number }) => ({
  cc: `CC ${number}`, cc14: `CC ${number} and ${number + 32}`, pitchbend: 'Pitch bend',
}[type] ?? `Note ${number}`);
const midiPresent = () => state.midi.devices.some(({ present }) => present);

// Things have a path and a text; also has another path whose knobs are to be shown with it.
function learnEntries(things) {
  const { problem, mappings } = state.midi;
  return things.flatMap(({ path, text, also }) => [
    { text, disabled: problem && !midiPresent(), note: problem, act: () => send({ t: 'midiLearn', p: path }) },
    ...mappings.filter(({ p }) => p && (p === path || p === also)).map(mapping => (
      { text: `Remove ${sourceName(mapping)} (${mapping.device})`, act: () => send({ t: 'midiRemove', id: mapping.id }) })),
  ]);
}
// Only that, for a button or a level
function offersLearn(item, path, text = 'Learn MIDI') {
  offersMenu(item, (x, y) => openMenu(x, y, controlName(path), learnEntries([{ path, text }])));
}

// --- What a strip offers

const kRoles = [['none', 'None'], ['main', 'Main'], ['speakerB', 'Speaker B', 'Receives the Main mix when enabled, otherwise silent'],
  ['phones1', 'Phones 1'], ['phones2', 'Phones 2'], ['phones3', 'Phones 3'], ['phones4', 'Phones 4']];
function openStripMenu(x, y, { row, ch, stereo, name, level, pan }) {
  const pair = ch >> 1, base = `/${row}/${ch + 1}`, isOutput = row === 'output', other = path => path.replace(/\d+/, ch + 2);
  const learn = (path, what) => ({ path, text: `Learn MIDI for the ${what}`, also: stereo && other(path) });
  const { main, speakerB, phones, talkInput } = state.roles;
  const role = main === pair + 1 ? 'main' : speakerB === pair + 1 ? 'speakerB'
    : phones.includes(pair + 1) ? `phones${phones.indexOf(pair + 1) + 1}` : 'none';
  const talks = talkInput === ch + 1 || stereo && talkInput === ch + 2;
  const isAway = isHidden(row, pair), groups = (kind, text) => ({ kind, text, row, ch });
  const count = channels(row).length;
  openMenu(x, y, name, [
    { text: 'Reset to 0 dB', act: () => { gesture++; set(level, 1, gesture); } },
    { text: 'Rename', act: () => rename(row, ch) },
    { text: isAway ? 'Show' : 'Hide', disabled: !isAway && !canHide(row, pair), act: () => hide(row, pair, !isAway) },
    (ch | 1) < count && { text: 'Stereo link', on: stereo, act: () => set(`/${row}/${2 * pair + 1}/link`, stereo ? 0 : 1) },
    groups('fader', 'Fader group'),
    !isOutput && groups('mute', 'Mute group'),
    !isOutput && groups('solo', 'Solo group'),
    ...isOutput ? [{ heading: 'Use as' }, ...kRoles.map(([use, text, note]) => (
      { text, note, on: role === use, act: () => send({ t: 'role', pair: pair + 1, role: use }) }))] : [],
    row === 'input' && { text: 'Use as talkback mic', on: talks, act: () => send({ t: 'talkInput', ch: talks ? 0 : ch + 1 }) },
    { heading: 'MIDI' },
    ...learnEntries([learn(level, 'fader'), ...isOutput ? [] : [learn(pan, 'pan'), learn(`${base}/mute`, 'mute'),
      learn(`${base}/solo`, 'solo')], ...(ch | 1) < count ? [{ path: `/${row}/${2 * pair + 1}/link`, text: 'Learn MIDI for the link' }] : []]),
  ]);
}
// An empty name restores the original. The names of a linked pair are two.
async function rename(row, ch) {
  const all = isLinked(row, ch) ? [ch & ~1, ch | 1] : [ch];
  for (const one of all) {
    const typed = await ask('Channel name', nameOf(row, one), `${kTitles[row]}, ${channels(row)[one].name}. Leave it empty for the original name.`);
    if (typed === null)
      return;
    send({ t: 'name', row, ch: one + 1, v: typed });
    // The service answers only if it stores something else.
    state.names[`${row}/${one + 1}`] = typed.trim() || channels(row)[one].name;
    build();
  }
}
// The outputs that a strip can show, with those ticked that it plays to
function openOutputMenu(x, y, row, ch) {
  openMenu(x, y, nameOf(row, ch), [...Array(pairs()).keys()].map(pair => (
    { text: mixName(pair), on: plays(row, ch, pair), act: () => showPair(row, ch, pair) })));
}

// --- Learning, and knobs that have no effect yet

let learning = null, notice = null, noticeTimer = 0;
// Actions have a text and act. ms is how long it stays, or 0.
function notify(text, actions = [], ms = 6000) {
  clearTimeout(noticeTimer);
  notice = text;
  kNotice.hidden = !text;
  kNotice.querySelector('span').textContent = text ?? '';
  kNotice.querySelector('p').replaceChildren(...actions.map(([label, act]) => {
    const button = element('button', '', null, label);
    button.onclick = act;
    return button;
  }));
  if (text && ms)
    noticeTimer = setTimeout(() => notify(null), ms);
}
const placeText = (path, at) => {
  if (path.endsWith('/pan'))
    return panText(at).toLowerCase();
  const level = toLevel(at, /^\/(input|playback)\//.test(path) ? kMaxSend : 1), text = dbText(level);
  return text === 'off' ? text : `${text} dB`;
};
const positionOf = path => path.endsWith('/pan') ? value(path) : toPos(value(path), /^\/(input|playback)\//.test(path) ? kMaxSend : 1);
const goalText = path => isLevel(path) && positionOf(path) <= 0 ? 'Move to minimum to pick up.'
  : `Move to ${placeText(path, positionOf(path))} to pick up.`;
function showLearning(message) {
  const { p: path, how, id, oneWay } = message, name = controlName(path), shape = shapeOf(path);
  learning = how === 'learning' ? path : null;
  if (learning) {
    const request = oneWay ? 'Turn the control in the opposite direction.'
      : shape === 'level' || shape === 'pan' ? `Turn a knob in both directions, or move a fader, to assign ${name}.`
      : shape === 'hold' ? `Press and release a button to assign ${name}.` : `Press a button to assign ${name}.`;
    return notify(request + (midiPresent() ? '' : ' No MIDI device is connected.'), [['Cancel', cancelLearn]], 0);
  }
  if (how === 'timedOut')
    return notify(`No MIDI input received. ${name} was not assigned.`);
  if (how === 'busy')
    return notify('MIDI Learn is active in another window. Retry when it has finished.');
  if (how !== 'learned')
    return notify(null);
  // The list of mappings comes right after this.
  setTimeout(() => {
    const own = state?.midi.mappings.find(mapping => mapping.id === id);
    if (!own)
      return notify(null);
    const same = ['device', 'type', 'channel', 'number'];
    const also = state.midi.mappings.filter(other => other.id !== id && same.every(key => other[key] === own[key]));
    const said = [`${sourceName(own)} of ${own.device} is assigned to ${name}.`];
    if (['level', 'pan'].includes(shape) && own.encoder === 'absolute' && own.pickup === 'soft')
      said.push(goalText(path));
    if (also.length)
      said.push(also.length > 2 ? `Also assigned to ${also.length} other controls.`
        : `Also assigned to ${also.map(targetName).join(' and ')}.`);
    notify(said.join(' '), also.length ? [['Remove other assignments', () => {
      also.forEach(other => send({ t: 'midiRemove', id: other.id }));
      notify(null);
    }]] : []);
  }, 150);
}
const targetName = mapping => controlName(mapping.p ?? mapping.target);
function cancelLearn() {
  if (learning)
    send({ t: 'midiCancel' });
}
function showWaiting({ p: path, pos }) {
  if (!learning)
    notify(`Controller position for ${controlName(path)}: ${placeText(path, pos)}. ${goalText(path)}`, [], 2000);
}

// --- Questions

const kAsk = $('#ask');
// Resolves to what was typed, or null. Without a value it is a question: true or false.
function ask(title, value, text = '', yes = 'OK') {
  const field = kAsk.querySelector('input'), words = kAsk.querySelector('p');
  const isQuestion = value === undefined;
  kAsk.querySelector('h2').textContent = title;
  words.textContent = text;
  words.hidden = !text;
  field.hidden = isQuestion;
  field.value = value ?? '';
  kAsk.querySelector('.yes').textContent = yes;
  kAsk.showModal();
  if (!isQuestion)
    field.select();
  return new Promise(done => {
    // A browser may tell of the closing much later, even when the next question is open.
    kAsk.querySelector('form').onsubmit = ({ submitter }) => {
      const agreed = submitter.value === 'yes';
      done(isQuestion ? agreed : agreed ? field.value.slice(0, 100) : null); // the service shortens it further
    };
    kAsk.onclose = () => kAsk.open || done(isQuestion ? false : null);
  });
}
