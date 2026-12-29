import starlight from '@astrojs/starlight';
import { defineConfig } from 'astro/config';
import starlightImageZoom from 'starlight-image-zoom';
import starlightLinksValidator from 'starlight-links-validator';
import { sidebar } from './src/sections.mjs';

export default defineConfig({
	site: 'https://adamcathersides.github.io',
	base: '/hdspmixer-ng',
	redirects: { '/another-computer': '/hdspmixer-ng/remote-control/socket-over-ssh/' }, // linked from release 1.0.0
	trailingSlash: 'always',
	vite: { server: { fs: { allow: ['..'] } } }, // the app's fonts
	integrations: [
		starlight({
			title: 'hdspmixer-ng',
			description: 'Mixer for RME HDSP and HDSPe sound cards on Linux',
			logo: { src: '../data/hdspmixerng.svg' },
			favicon: '/icon.svg',
			social: [{ icon: 'github', label: 'GitHub', href: 'https://github.com/adamcathersides/hdspmixer-ng' }],
			editLink: { baseUrl: 'https://github.com/adamcathersides/hdspmixer-ng/edit/main/site/' },
			customCss: ['@fontsource/barlow/400.css', '@fontsource/barlow/600.css', './src/styles/mixer.css'],
			components: { PageTitle: './src/components/PageTitle.astro' },
			plugins: [starlightImageZoom(), starlightLinksValidator()],
			tableOfContents: { minHeadingLevel: 2, maxHeadingLevel: 2 },
			sidebar,
		}),
	],
});
