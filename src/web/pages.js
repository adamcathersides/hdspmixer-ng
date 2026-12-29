// SPDX-License-Identifier: GPL-2.0-or-later
// The pages at the side: settings, card and help, with the texts of the window. And what
// happens when a button of the mixer or a key is pressed.
'use strict';

const kPage = $('#page'), kParts = $('#page > div');
let page = '';            // 'settings', 'card', 'help' or none
let unfolded = 0;         // the mapping whose choices are shown
let choosing = '';        // 'osc' or 'web' while its network is being chosen
let isStale = false;      // to be shown anew when nobody types in it any more

// --- Parts. Everything that takes the focus has a key, to get it back when all is made anew.

const part = (title, ...items) => {
  const made = element('section');
  element('h2', '', made, title);
  made.append(...items.flat(Infinity).filter(Boolean));
  return made;
};
const note = (text, className = '') => text && element('p', `note ${className}`, null, text);
function action(text, act, { key = text, disabled = false, title = '' } = {}) {
  const button = element('button', '', null, text);
  Object.assign(button, { onclick: act, disabled, title });
  button.dataset.key = key;
  return button;
}
function toggle(text, on, act, { key = text, title = '', disabled = false } = {}) {
  const button = action(text, act, { key, title, disabled });
  button.className = 'toggle';
  button.setAttribute('role', 'switch');
  button.setAttribute('aria-checked', Boolean(on));
  return button;
}
// Options are [value, text, title].
function choice(title, options, now, pick, { key = title, disabled = false } = {}) {
  const made = element('div', 'choice');
  element('h3', '', made, title);
  const group = element('div', '', made);
  group.setAttribute('role', 'radiogroup');
  group.setAttribute('aria-label', title);
  for (const [one, text, tip = ''] of options) {
    const button = action(text, () => pick(one), { key: `${key} ${one}`, title: tip, disabled });
    button.setAttribute('role', 'radio');
    button.setAttribute('aria-checked', one === now);
    group.append(button);
  }
  return made;
}
function line(title, text, light = '') {
  const made = element('p', 'line');
  element('span', '', made, title);
  if (light)
    element('i', light, made);
  element('b', '', made, text);
  return made;
}
function numberField(label, now, least, most, pick, key = label) {
  const made = element('label', 'line', null, label), field = element('input', '', made);
  Object.assign(field, { type: 'number', min: least, max: most, value: now || '', inputMode: 'numeric' });
  field.dataset.key = key;
  field.onchange = () => {
    const number = Number(field.value);
    if (Number.isInteger(number) && number >= least && number <= most)
      pick(number);
    else
      field.value = now || '';
  };
  return made;
}
const row = (...items) => {
  const made = element('div', 'actions');
  made.append(...items.filter(Boolean));
  return made;
};

// --- What this browser shows

const lookSwitch = (name, text, title, more) => toggle(text, look[name], () => setLook({ [name]: !look[name] }), { key: name, title, ...more });
const lookChoice = (name, title, options, more) => choice(title, options, look[name], to => setLook({ [name]: to }), { key: name, ...more });

function themePart() {
  const list = element('div', 'themes'), present = JSON.parse(localStorage.colors ?? 'null') ?? kThemes.dark.colors;
  for (const [name, { title, colors }] of [['window', { title: 'As in the window', colors: present }], ...Object.entries(kThemes)]) {
    const button = action('', () => setLook({ theme: name }), { key: `theme ${name}` });
    const sample = element('span', 'sample', button);
    for (const color of Object.keys(colors))
      sample.style.setProperty(`--${color}`, colors[color]);
    for (const hue of [0, 1, 2])
      element('i', '', sample).style.background = colors[`hue${hue}`];
    element('span', '', button, title);
    button.setAttribute('aria-pressed', look.theme === name);
    list.append(button);
  }
  return part('Theme', list);
}
const canFill = Boolean(document.documentElement.requestFullscreen);
const toggleFullscreen = () => document.fullscreenElement ? document.exitFullscreen() : document.documentElement.requestFullscreen?.();
const zoomBy = step => {
  const tens = (look.sizing === 'zoom' ? look.zoom : 100) / 10, next = step > 0 ? Math.floor(tens) + 1 : Math.ceil(tens) - 1;
  setLook({ sizing: 'zoom', zoom: 10 * Math.max(5, Math.min(30, next)) });
};
function lookParts() {
  return [
    note('Theme, view, faders and meters are settings of this browser only.', 'dim'),
    themePart(),
    part('View',
      lookChoice('sizing', 'Size', [['traditional', 'Traditional', 'Fixed size (Ctrl+0)'],
        ['scaled', 'Scaled', 'All channels fit into the page (Z)'], ['zoom', `Zoom ${look.zoom} %`]]),
      look.sizing === 'zoom' && row(action('−', () => zoomBy(-1), { key: 'smaller', title: 'Smaller' }), action('+', () => zoomBy(1), { key: 'larger', title: 'Larger' })),
      canFill && toggle('Fullscreen', document.fullscreenElement, toggleFullscreen, { title: 'F11' })),
    part('Faders',
      lookSwitch('faderDoubleClick', 'Double-click to set 0 dB', 'The Home key sets 0 dB regardless of this setting'),
      lookSwitch('perStripOutputs', 'Per-strip outputs', 'Each input and playback has its own output selector, instead of all showing the selected output (S)')),
    part('Control room', lookSwitch('viewButtons', 'View buttons', 'Buttons for the mixer rows and Submix, as in the original hdspmixer')),
    part('Meters',
      lookChoice('meterShows', 'Show', [['both', 'RMS and peak', 'Bar: RMS. Line: peak'], ['peak', 'Peak', 'Bar: peak. Line: peak hold'], ['rms', 'RMS', 'Bar: RMS']]),
      lookChoice('meterRange', 'Range', [40, 60, 90].map(range => [range, `${range} dB`, `Scale from −${range} dB`])),
      lookChoice('meterFall', 'Release', [['slow', 'Slow', '8.3 dB per second'], ['medium', 'Medium', '15 dB per second'], ['fast', 'Fast', '23.7 dB per second']]),
      lookChoice('meterHold', 'Peak hold', [[0, 'Off'], [1.5, '1.5 s'], [5, '5 s'], [-1, 'Until clicked']], { disabled: look.meterShows === 'rms' }),
      lookChoice('overHold', 'Over hold', [['3', '3 s'], ['click', 'Until clicked']]),
      numberField('Over threshold (samples)', look.overSamples, 1, 15, overSamples => setLook({ overSamples })),
      lookSwitch('peakReadout', 'Peak readout', 'The highest peak in dB above each fader'),
      lookSwitch('meterSegments', 'Segments', 'Segmented meter display'),
      lookSwitch('meterRmsPlus3', 'RMS +3 dB', 'AES-17: a full-scale sine reads 0 dB', { disabled: look.meterShows === 'peak' }),
      row(action('Reset peaks and overs', clearHeld),
          action('Restore defaults', () => setLook(kMeterLook), { title: 'Restores the meter settings only',
            disabled: Object.entries(kMeterLook).every(([name, usual]) => look[name] === usual) }))),
  ];
}

// --- MIDI

function mappingEntry(mapping) {
  const { id, device, type, encoder, pickup, button, p } = mapping, name = targetName(mapping);
  const shape = shapeOf(p ?? mapping.target), turns = shape === 'level' || shape === 'pan', endless = turns && encoder !== 'absolute';
  const present = state.midi.devices.some(one => one.name === device && one.present), isOpen = unfolded === id;
  const source = `${sourceName(mapping)}, channel ${mapping.channel}`;
  const head = action(name, () => { unfolded = isOpen ? 0 : id; showPage(); }, { key: `mapping ${id}` });
  head.className = 'mapping';
  head.classList.toggle('dim', !present || !p);
  head.setAttribute('aria-expanded', isOpen);
  element('small', '', head, p ? source : `${source}. Unavailable at this sample rate.`);
  if (!isOpen)
    return [head];
  const edit = option => to => {
    const { p: _, ...whole } = mapping;
    send({ ...whole, t: 'midiEdit', [option]: to });
  };
  const tip = 'Encoder increment and decrement values. Refer to the controller’s documentation.';
  const box = element('div', 'mappingBox');
  box.append(...[
    turns && type === 'cc' && choice('Controller type', [[false, 'Absolute', 'Transmits position. For faders and potentiometers.'],
      [true, 'Relative', 'Transmits direction and amount of movement. For endless encoders.']], endless,
      to => to !== endless && edit('encoder')(to ? 'twosComplement' : 'absolute')),
    endless && choice('Increment / decrement', [['twosComplement', '1 / 127', tip], ['offset', '65 / 63', tip],
      ['signBit', '1 / 65', tip], ['signBitReversed', '65 / 1', tip]], encoder, edit('encoder')),
    turns && !endless && choice('Takeover', [['soft', 'Pickup', 'No change until the controller matches the current value'],
      ['jump', 'Jump', 'Immediately follows the controller. May cause a sudden level change.']], pickup, edit('pickup')),
    shape === 'switch' && choice('Button', [['toggle', 'Toggle', 'Latching: each press switches between on and off'],
      ['follow', 'Momentary', 'On while the button is held']], button, edit('button')),
    row(action('Remove', () => send({ t: 'midiRemove', id }), { key: `remove ${id}`, title: 'Remove this MIDI assignment' })),
  ].filter(Boolean));
  return [head, box];
}
function midiPart() {
  const { problem, devices, mappings } = state.midi;
  return part('MIDI', note(problem, 'error'),
    note('To assign a MIDI controller, right-click a mixer control, or press and hold the name of a strip, and select Learn MIDI.', 'dim'),
    devices.map(({ name, present, output, feedback }) => [
      element('h3', '', null, present ? name : `${name} (not connected)`),
      (output || !feedback) && toggle('Send feedback', feedback, () => send({ t: 'midiFeedback', device: name, on: !feedback }),
        { key: `feedback ${name}`, title: 'For controllers with indicators, LED rings or motorised faders' }),
      ...mappings.filter(({ device }) => device === name).sort((a, b) => a.id - b.id).map(mappingEntry),
    ].flat()));
}

// --- Remote control: over OSC, and by this very page

const isLosing = 'This browser can lose its connection to the mixer. The page is then at another address, or not available at all.';
function networkPart(key, title, texts, more) {
  const now = state[key], { on, state: is, problem, choices, port } = now, isChoosing = choosing === key, isWeb = key === 'web';
  const fields = isWeb ? ['on', 'interface', 'network', 'port'] : ['on', 'interface', 'network', 'port', 'any', 'pickup', 'devices'];
  const change = async (changes, isAsked = isWeb) => {
    choosing = '';
    if (!isAsked || await ask('Change the web interface?', undefined, isLosing, 'Change'))
      send({ t: isWeb ? 'setWeb' : 'setOsc', ...Object.fromEntries(fields.map(name => [name, now[name]])), ...changes });
    showPage();
  };
  const choose = () => {
    send({ t: isWeb ? 'getWeb' : 'getOsc' });
    choosing = key;
    showPage();
  };
  const power = () => on ? change({ on: false }) : isChoosing ? (choosing = '', showPage()) : choose();
  return part(title, toggle(texts.power, on || isChoosing, power, { key: `${key} on`, title: 'A network must be selected first' }),
    note(on || isChoosing ? texts.on : texts.off, on || isChoosing ? '' : 'dim'),
    note(is === 'waiting' && on ? '' : problem, 'error'),
    isChoosing && [element('h3', '', null, 'Select a network'), ...choices.map(({ interface: name, network, address, loopback }) => (
      toggle(loopback ? 'This computer only' : `${address} (${name})`, on && name === now.interface && network === now.network,
        () => change({ on: true, interface: name, network }), { key: `${key} ${name} ${network}` })))],
    on && !isChoosing && [note(is === 'listening' ? texts.listening : is === 'waiting' ? problem : ''),
      row(action('Change network', choose, { key: `${key} network` })),
      numberField('Port', port, 1024, 65535, to => change({ port: to }), `${key} port`), ...more(change)]);
}
function oscPart() {
  const { at, heard, devices, strangers, any, pickup } = state.osc, [address, port] = at.split(':');
  return networkPart('osc', 'Remote control (OSC)', {
    power: 'Enable network remote control',
    off: 'Allows applications such as TouchOSC and Open Stage Control to operate the mixer.',
    on: 'OSC does not support authentication. An allowed device, or one impersonating it, can change any level.',
    listening: `Listening on ${address}, port ${port} only. Enter these values in the remote application.`,
  }, change => [
    !heard && note('No messages received. If this persists, check the firewall settings of this computer.', 'dim'),
    ...strangers.map(stranger => row(element('b', '', null, `${stranger} requests access`),
      action('Allow', () => change({ devices: [...devices, { address: stranger, feedbackPort: 0 }] }), { key: `allow ${stranger}`, title: 'Allow this device to change any level' }))),
    devices.length > 0 && element('h3', '', null, 'Allowed devices'),
    !devices.length && !strangers.length && !any && note('No devices allowed. Operate a control in the remote application to list its device here.', 'dim'),
    ...devices.flatMap(device => [row(element('b', '', null, device.address),
      action('Remove', () => change({ devices: devices.filter(other => other !== device) }), { key: `remove ${device.address}` })),
      numberField('Feedback port', device.feedbackPort, 0, 65535, feedbackPort => (
        change({ devices: devices.map(other => other === device ? { ...device, feedbackPort } : other) })), `feedback ${device.address}`)]),
    toggle('Allow any device on this network', any, () => change({ any: !any }), { title: 'Any device on this network can change any level without approval' }),
    choice('Takeover', [['untold', 'Automatic', 'Jump if the application receives feedback, otherwise Pickup'],
      ['never', 'Jump', 'Immediately follows the application. May cause a sudden level change.'],
      ['always', 'Pickup', 'No change until the control passes the current value']], pickup, to => change({ pickup: to }), { key: 'oscPickup' }),
  ]);
}
function webPart() {
  const { at, browsers, waiting } = state.web;
  return networkPart('web', 'Web interface', {
    power: 'Enable the web interface',
    off: 'Allows a browser on a phone, a tablet or another computer to operate the mixer.',
    on: 'The connection is not encrypted. Use a network that you trust. An allowed browser can change all settings, and allow others.',
    listening: `Open http://${at} in a browser on this network.`,
  }, () => [
    ...waiting.map(({ id, name, code }) => row(element('b', '', null, `${name} requests access with the code ${code}`),
      action('Allow', () => send({ t: 'webAllow', id }), { key: `allow ${id}`, title: 'Its page must show the same code.' }))),
    browsers.length > 0 && element('h3', '', null, 'Allowed browsers'),
    ...browsers.map(({ id, name, present }) => row(element('span', '', null, `${name}${present ? '' : ' (not connected)'}`),
      action('Remove', async () => {
        if (await ask(`Remove ${name}?`, undefined, 'If this is the browser that you are using, it loses access.', 'Remove'))
          send({ t: 'webRemove', id });
      }, { key: `remove ${id}` }))),
  ]);
}

// --- The card's own settings, as in CardPage.qml and CardTexts.qml

const kItems = { AutoSync: 'External', Word: 'Word clock', 'ADAT Sync': 'ADAT sync', IEC958: 'SPDIF', None: 'None', 'Lo Gain': 'Low gain',
                 'Hi Gain': 'High gain', 'No Lock': 'No lock', Lock: 'Lock, not in sync', Sync: 'In sync' };
const kHz = rate => `${rate / 1000} kHz`;
const itemText = name => {
  const [, rate] = /^Internal ([0-9.]+) kHz$/.exec(name) ?? [];
  return rate ? `${Number(rate)} kHz` : kItems[name] ?? name;
};
function cardParts() {
  const { controls, kept, problem } = state.cardSettings;
  if (!controls.length)
    return [note('The settings of this card are not supported yet. Use alsamixer to change them.'), note(problem, 'error')];
  // The first of several with the same name has no number.
  const named = name => {
    const [, base, index] = /^(.*Lock Status) (\d)$/.exec(name) ?? [];
    return controls.find(one => base ? one.name === base && one.index === Number(index) : one.name === name && !one.index);
  };
  const itemOf = name => named(name)?.items?.[named(name).value] ?? '';
  const setCard = (name, to) => send({ t: 'setCard', name, value: to });
  const pick = (name, title, question, asks = () => Boolean(question)) => {
    const control = named(name);
    return control && choice(title, control.items.map((item, i) => [i, itemText(item)]), control.value, async to => {
      if (to !== control.value && (!asks(to, control.value) || await ask(title, undefined, question, 'Change')))
        setCard(name, to);
    }, { key: name });
  };
  const flip = (name, text, title) => named(name) && toggle(text, named(name).value === 1, () => setCard(name, named(name).value ? 0 : 1), { key: name, title });
  const lock = (name, title) => named(name) && line(title, itemText(itemOf(name)), { Sync: 'ready', Lock: 'warning' }[itemOf(name)] ?? 'none');
  const listed = (name, title) => named(name) && line(title, Number(itemOf(name)) > 0 ? kHz(Number(itemOf(name))) : 'None');

  // As in CardModel::synced: the driver calls the card master as long as it does not follow.
  const isExternal = itemOf('Sample Clock Source') === 'AutoSync', from = itemOf('AutoSync Reference');
  const lockName = { Word: 'Word Clock Lock Status', IEC958: 'SPDIF Lock Status', 'ADAT Sync': 'ADAT Sync Lock Status' }[from]
    ?? (named(`ADAT Lock Status ${from.slice(4)}`) ? `ADAT Lock Status ${from.slice(4)}` : 'ADAT Lock Status');
  const isSynced = Boolean(from) && from !== 'None' && itemOf('System Clock Mode') !== 'Master'
    && (!named(lockName) || itemOf(lockName) === 'Sync');
  const rate = named('System Sample Rate')?.value, louder = 'This setting is louder. Turn the monitors and headphones down first.';
  const analog = [pick('AD Gain', 'Input level'), pick('DA Gain', 'Output level', louder, (to, now) => to < now),
    pick('Phones Gain', 'Headphones level', louder, (to, now) => to < now), flip('XLR Breakout Cable', 'XLR breakout cable'),
    flip('Analog Extension Board', 'Analog extension board', 'ADAT1 uses the internal connector')].filter(Boolean);
  return [
    note(problem, 'error'),
    part('Clock', pick('Sample Clock Source', 'Source', 'Changing the clock interrupts audio. Programs that are recording or playing may stop.'),
      pick('Preferred Sync Reference', 'Preferred external source', 'The card is using an external clock. Changing the source can interrupt audio.', () => isExternal),
      line('Sample rate', rate > 0 ? kHz(rate) : 'Unknown'),
      line('In use', !isExternal ? 'Internal clock' : isSynced ? itemText(from) : 'External, not in sync', isExternal && !isSynced ? 'warning' : '')),
    part('Sync check', lock('ADAT Lock Status', 'ADAT'), lock('ADAT Lock Status 1', 'ADAT1'), lock('ADAT Lock Status 2', 'ADAT2'),
      lock('ADAT Lock Status 3', 'ADAT3'), lock('SPDIF Lock Status', 'SPDIF'), lock('Word Clock Lock Status', 'Word clock'),
      lock('ADAT Sync Lock Status', 'ADAT sync'), listed('External Rate', 'External sample rate')),
    part('SPDIF', pick('IEC958 Input Connector', 'Input'), listed('SPDIF Sample Rate', 'Input sample rate'),
      flip('IEC958 Output also on ADAT1', 'Output also on ADAT1', 'The optical output of ADAT1 carries SPDIF'),
      flip('IEC958 Professional Bit', 'Professional', 'Channel status of the output: professional instead of consumer'),
      flip('IEC958 Emphasis Bit', 'Emphasis', 'Channel status of the output: the signal has emphasis'),
      flip('IEC958 Non-audio Bit', 'Non-audio', 'Channel status of the output: data such as AC-3, not PCM audio')),
    analog.length > 0 && part('Analog', ...analog),
    part('At startup', note(kept.length ? 'The settings changed here are restored when the mixer service starts.'
      : 'Nothing has been changed here. The card keeps its present settings until it is restarted.', 'dim'),
      row(action('Do not restore', () => send({ t: 'forgetCard' }), { disabled: !kept.length, title: 'The present settings of the card stay as they are' }))),
  ];
}

// --- Help

const kKeys = [['X', 'Switch between mixer and matrix'], ['V', 'Switch between mixer and meters'], ['M', 'Mixer'],
  ['1, 2, 3', 'Show or hide a mixer row'], ['S', 'Per-strip outputs on or off'], ['C', 'Show or hide the control room'],
  ['D, O, B', 'Dim, mono, Speaker B'], ['Hold T', 'Talk'], ['Ctrl+1 … 8', 'Recall a snapshot, where the browser leaves these keys to the page'],
  ['Ctrl+Z', 'Undo'], ['Ctrl+Shift+Z', 'Redo'], ['K', 'Card settings: clock, SPDIF, levels'], ['Z', 'Scale to the page on or off'],
  ['Ctrl+0', 'Traditional size'], ['F11', 'Fullscreen on or off'], ['Ctrl+,', 'Settings'], ['F1', 'Help'], ['Esc', 'Close settings or help']];
function helpParts() {
  const link = (text, address) => {
    const made = element('a', '', null, text);
    Object.assign(made, { href: address, target: '_blank', rel: 'noreferrer' });
    return made;
  };
  const project = 'https://github.com/adamcathersides/hdspmixer-ng';
  return [
    part('HDSPMixer-NG', state.version && note(`Version ${state.version}`),
      note('A mixer for RME HDSP and HDSPe sound cards. Free software, licensed under the GPL, version 2 or later. Not affiliated with RME.', 'dim'),
      row(link('Documentation', 'https://adamcathersides.github.io/hdspmixer-ng/'), link('Releases', `${project}/releases`), link('Report a problem', `${project}/issues`))),
    part('Operation', ...[
      look.perStripOutputs ? 'Click the output below a strip to select another for its fader and pan.' : 'Click an output to display and edit its mix.',
      'Drag to adjust a fader. Hold Shift for fine adjustment.', 'Click the number below a fader to type a level.',
      'Right-click a strip, or press and hold its name, for its name, groups, outputs and MIDI.',
      'The mix remains active after this page is closed.'].map(text => note(text))),
    part('Keyboard shortcuts', ...kKeys.map(([keys, does]) => {
      const made = element('p', 'keys');
      element('b', '', made, keys);
      element('span', '', made, does);
      return made;
    })),
  ];
}

// --- The page

const kPages = {
  settings: { title: 'Settings', about: ['midi', 'osc', 'web'], make: () => [...lookParts(), midiPart(), oscPart(), webPart()] },
  card: { title: 'Card', about: ['cardSettings'], make: cardParts },
  help: { title: 'Help', about: [], make: helpParts },
};
// Anew, unless it is not about what has changed
function showPage(changed) {
  kPage.hidden = !page || !state;
  for (const button of document.querySelectorAll('[data-page]'))
    button.setAttribute('aria-pressed', button.dataset.page === page);
  if (kPage.hidden || changed && !kPages[page].about.includes(changed))
    return;
  const { activeElement: focused } = document, { scrollTop } = kPage;
  isStale = Boolean(changed) && focused.matches('#page input');
  if (isStale)
    return;
  const key = kParts.contains(focused) ? focused.dataset.key : null;
  kPage.querySelector('h1').textContent = kPages[page].title;
  kParts.replaceChildren(...kPages[page].make().filter(Boolean));
  kPage.scrollTop = scrollTop;
  if (key)
    [...kParts.querySelectorAll('[data-key]')].find(item => item.dataset.key === key)?.focus({ preventScroll: true });
}
kParts.addEventListener('focusout', () => setTimeout(() => { if (isStale) showPage(); }));
function openPage(name) {
  page = page === name ? '' : name;
  unfolded = 0;
  choosing = '';
  if (page === 'settings') { // the networks of this moment
    send({ t: 'getOsc' });
    send({ t: 'getWeb' });
  }
  showPage();
  if (page) {
    kPage.scrollTop = 0;
    kPage.querySelector('.close').focus({ preventScroll: true });
  }
}
document.addEventListener('fullscreenchange', () => showPage());

// --- Buttons and keys

kPage.querySelector('.close').onclick = () => openPage(page);
for (const button of document.querySelectorAll('[data-page]'))
  button.onclick = () => openPage(button.dataset.page);
$('#more').onclick = event => openMenu(event.clientX, event.clientY, 'hdspmixer-ng', [
  { text: 'Card', act: () => openPage('card') }, { text: 'Settings', act: () => openPage('settings') }, { text: 'Help', act: () => openPage('help') },
  canFill && { text: 'Fullscreen', on: Boolean(document.fullscreenElement), act: toggleFullscreen }]);
for (const button of document.querySelectorAll('[data-view]'))
  button.onclick = () => choose(mix, button.dataset.view);
$('#mix').onchange = event => choose(Number(event.target.value));
$('#undo').onclick = () => send({ t: 'undo' });
$('#redo').onclick = () => send({ t: 'redo' });
$('#panelTitle').onclick = foldPanel;
$('#segments').onclick = () => setLook({ meterSegments: !look.meterSegments });
for (const name of ['inputsPostFader', 'playbacksPostFader'])
  $(`#${name}`).onclick = () => setLook({ [name]: !look[name] });
for (const button of document.querySelectorAll('[data-row]'))
  button.onclick = () => foldRow(button.dataset.row);
$('#submix').onclick = () => setLook({ perStripOutputs: !look.perStripOutputs });
$('#clearOvers').onclick = clearOvers;
$('#clearSolos').onclick = () => {
  gesture++; // one for all
  for (const row of ['input', 'playback'])
    channels(row).forEach((_, ch) => { if (isSoloed(row, ch)) set(`/${row}/${ch + 1}/solo`, 0, gesture); });
};
for (const dialog of [kLevel, kSnapshot, kAsk]) {
  dialog.querySelector('.close').onclick = () => dialog.close();
  dialog.addEventListener('click', event => { if (event.target === dialog) dialog.close(); });
}
// Those of the window, if the browser leaves them to us
addEventListener('keydown', event => {
  const key = event.key.toLowerCase(), isTyping = event.target.matches('input, select');
  if (event.key === 'Escape' && learning)
    return cancelLearn();
  if (!state || event.altKey || event.metaKey || $('dialog[open]') || isTyping)
    return;
  const rowName = Object.keys(kRows)[Number(key) - 1], { main, speakerB } = state.roles;
  const toView = other => choose(mix, view === other ? 'mixer' : other), flip = path => set(path, value(path) ? 0 : 1);
  const act = event.ctrlKey ? {
    z: () => send({ t: event.shiftKey ? 'redo' : 'undo' }), ',': () => openPage('settings'), 0: () => setLook({ sizing: 'traditional' }),
    ...(/^[1-8]$/.test(key) && { [key]: () => state.snapshots.slots[key - 1].filled && send({ t: 'snapshot', slot: Number(key), do: 'recall' }) }),
  }[key] : rowName && view !== 'matrix' ? () => foldRow(rowName) : {
    c: foldPanel, x: () => toView('matrix'), v: () => toView('meters'), m: () => choose(mix, 'mixer'),
    s: () => setLook({ perStripOutputs: !look.perStripOutputs }), z: () => setLook({ sizing: look.sizing === 'scaled' ? 'traditional' : 'scaled' }),
    d: main && (() => flip('/master/dim')), o: main && (() => flip('/master/mono')), b: main && speakerB && (() => flip('/master/speakerB')),
    t: () => talk('t'), k: () => openPage('card'), f1: () => openPage('help'), escape: page && (() => openPage(page)),
  }[key];
  if (!act)
    return;
  event.preventDefault();
  if (!event.repeat)
    act();
});
addEventListener('keyup', event => { if (event.key.toLowerCase() === 't' && talking === 't') release(); });

connect();
requestAnimationFrame(drawMeters);
