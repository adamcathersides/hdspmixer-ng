// The sections of the site, in order. Each has the colour of an output in the mixer.
// `dir` is its folder in src/content/docs; a new page there also needs a line here, with
// '> ' before it if it belongs to the page above.
export const sections = [
	{ label: 'Getting started', dir: 'getting-started', colour: 'blue', pages: ['supported-cards', 'install', 'first-setup', 'from-hdspmixer', 'test-your-card'] },
	{ label: 'Mixing', dir: 'mixing', colour: 'violet', pages: ['window', 'output-mixes', 'headphone-mix', 'mute-solo-link', 'matrix', 'per-strip-outputs', 'meters'] },
	{ label: 'Control room', dir: 'control-room', colour: 'orange', pages: ['monitors', 'dim-mono', 'talkback'] },
	{ label: 'Sessions', dir: 'sessions', colour: 'teal', pages: ['snapshots', 'undo', 'groups', 'sample-rates'] },
	{ label: 'Remote control', dir: 'remote-control', colour: 'pink', pages: ['midi', 'osc', '> open-stage-control', 'web-interface'] },
	{ label: 'Another computer', dir: 'another-computer', colour: 'blue', pages: [''] },
	{ label: 'Themes', dir: 'themes', colour: 'green', pages: [''] },
	{ label: 'Troubleshooting', dir: 'troubleshooting', colour: 'amber', pages: ['no-sound', 'fader-does-nothing', 'silent-after-reboot', 'old-hdspmixer', 'known-limits'] },
	{ label: 'Reference', dir: 'reference', colour: 'steel', pages: ['settings', 'card', 'shortcuts', 'osc-addresses', 'files', 'service', 'hdspe-drivers', 'build'] },
];

const entry = (dir, page) => (page.startsWith('> ') ? { slug: `${dir}/${page.slice(2)}`, attrs: { class: 'nested' } } : `${dir}/${page}`);

export const sidebar = sections.map(({ label, dir, pages }) =>
	pages[0] === '' ? { label, slug: dir } : { label, items: pages.map((page) => entry(dir, page)) },
);
export const colourOf = (id) => sections.find(({ dir }) => id === dir || id.startsWith(`${dir}/`))?.colour ?? 'blue';
