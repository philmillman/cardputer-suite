// The web flasher, the SD card page and the simulator, served as static assets from
// Cloudflare. `python3 -I build.py` fills dist/ first (wrangler.config.ts names it), then
// `npm run deploy` from this folder.
import { defineConfig } from "cf/config";

export default defineConfig({
	worker: {
		name: "cardputer-flasher",
		compatibilityDate: "2026-11-16",
		domains: [
			"cardputer.philmill.dev",
		],
	},
});
