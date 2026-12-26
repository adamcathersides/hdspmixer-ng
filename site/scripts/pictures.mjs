// Takes all pictures of the site again, from the simulated card:
//   npm run pictures -- ../build/screenshot [name ...]
// Each is cut out of the window, at twice its size, with numbers where `marks` says.
import { execFile } from 'node:child_process';
import { mkdirSync, mkdtempSync, rmSync } from 'node:fs';
import { tmpdir } from 'node:os';
import { join, resolve } from 'node:path';
import { fileURLToPath } from 'node:url';
import { promisify } from 'node:util';
import sharp from 'sharp';
import { pictures } from './pictures.list.mjs';

const [tool, ...names] = process.argv.slice(2);
if (!tool) {
	console.error('Usage: npm run pictures -- <path to the built screenshot tool> [name ...]');
	process.exit(1);
}
const unknown = names.filter((name) => !pictures[name]);
if (unknown.length) {
	console.error(`No such picture: ${unknown.join(', ')}`);
	process.exit(1);
}
const scale = 2;
const target = fileURLToPath(new URL('../src/assets/pictures/', import.meta.url));
const scratch = mkdtempSync(join(tmpdir(), 'pictures-'));
mkdirSync(target, { recursive: true });

const run = promisify(execFile);
const numbers = (marks, width, height, radius) => Buffer.from(
	`<svg xmlns="http://www.w3.org/2000/svg" width="${width * scale}" height="${height * scale}" viewBox="0 0 ${width} ${height}">` +
	marks.map(([x, y], i) =>
		`<circle cx="${x}" cy="${y}" r="${radius}" fill="#ffd84d" stroke="#15171a" stroke-width="2"/>` +
		`<text x="${x}" y="${y + radius * 0.4}" text-anchor="middle" font-family="sans-serif" font-weight="700" font-size="${radius * 1.2}" fill="#15171a">${i + 1}</text>`).join('') +
	'</svg>');

async function take([name, { size = [1300, 960], args = [], crop, marks = [], radius = 12 }]) {
	const shot = join(scratch, `${name}.png`);
	await run(resolve(tool), ['--still', '--scale', String(scale), '--size', size.join('x'), ...args, shot],
		{ env: { ...process.env, QT_QPA_PLATFORM: 'offscreen' } });
	const [left, top, width, height] = crop ?? [0, 0, ...size];
	await sharp(shot)
		.extract({ left: left * scale, top: top * scale, width: width * scale, height: height * scale })
		.composite(marks.length ? [{ input: numbers(marks.map(([x, y]) => [x - left, y - top]), width, height, radius) }] : [])
		.png({ palette: true, quality: 92 })
		.toFile(join(target, `${name}.png`));
	console.log(name);
}
const wanted = Object.entries(pictures).filter(([name]) => !names.length || names.includes(name));
await Promise.all(Array.from({ length: 4 }, async () => {
	while (wanted.length)
		await take(wanted.shift());
}));
rmSync(scratch, { recursive: true });
