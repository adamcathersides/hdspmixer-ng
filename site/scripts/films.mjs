// Makes the clips of the site again: npm run films -- ../build/screenshot [name ...]
// Each scripts/films/<name>.film says what happens; its line "#! ..." has the arguments for
// tools/screenshot.cpp. The steps are described in tools/film.h. Needs ffmpeg.
import { execFileSync } from 'node:child_process';
import { mkdirSync, readdirSync, readFileSync } from 'node:fs';
import { resolve } from 'node:path';
import { fileURLToPath } from 'node:url';

const [tool, ...names] = process.argv.slice(2);
if (!tool) {
	console.error('Usage: npm run films -- <path to the built screenshot tool> [name ...]');
	process.exit(1);
}
const scripts = fileURLToPath(new URL('films/', import.meta.url));
const target = fileURLToPath(new URL('../src/assets/clips/', import.meta.url));
mkdirSync(target, { recursive: true });
const all = readdirSync(scripts).filter((file) => file.endsWith('.film')).map((file) => file.slice(0, -5));
for (const name of names.length ? names : all) {
	const args = readFileSync(`${scripts}${name}.film`, 'utf8').match(/^#! *(.*)$/m)?.[1].split(/\s+/).filter(Boolean) ?? [];
	execFileSync(resolve(tool), [...args, '--film', `${scripts}${name}.film`, `${target}${name}.mp4`],
		{ env: { ...process.env, QT_QPA_PLATFORM: 'offscreen' }, stdio: ['ignore', 'ignore', 'inherit'] });
	console.log(name);
}
