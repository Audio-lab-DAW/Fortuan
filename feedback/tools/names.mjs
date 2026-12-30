// The names of the functions in released builds, for crash reports: from a folder, else from the release `crash-symbols`.
import { readFileSync, writeFileSync, mkdirSync, existsSync } from 'node:fs';
import { join } from 'node:path';
import { gunzipSync } from 'node:zlib';
import { symbols } from '../desk/crashes.js';

const PLATS = ['mac-arm64', 'mac-x64', 'win-x64', 'linux-x64'], RELEASE = 'https://github.com/Fortuan421/Fortuan/releases/download/crash-symbols/';

export function names(folder) {
  const tables = new Map();
  return async ({ ver, build, plat }) => {
    // Strangers sent these three: nothing else may reach a path or an address.
    if (!/^[0-9.]{1,20}$/.test(ver) || !/^[0-9]{0,20}$/.test(build) || !PLATS.includes(plat)) return;
    const file = `symbols-${ver}-${build}-${plat}.txt.gz`;
    if (!tables.has(file)) {
      let t;
      try {
        const path = join(folder, file);
        if (existsSync(path)) t = symbols(gunzipSync(readFileSync(path)).toString());
        else {
          const r = await fetch(RELEASE + file); if (!r.ok) throw new Error(r.status);
          const zip = Buffer.from(await r.arrayBuffer());
          t = symbols(gunzipSync(zip).toString());
          mkdirSync(folder, { recursive: true }); writeFileSync(path, zip);
        }
      } catch (e) { console.error(`No symbols from ${file}: ${e.message}`); }
      tables.set(file, t);
    }
    return tables.get(file);
  };
}
