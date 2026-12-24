// Every picture a page names exists under static/. Docusaurus checks markdown images itself, but
// not the `src` and `dark` props of <Screenshot>, which become plain URLs.
//
//   npm test   (from website/)

import {test} from 'node:test';
import assert from 'node:assert/strict';
import {existsSync, readdirSync, readFileSync, statSync} from 'node:fs';
import {join, relative} from 'node:path';
import {fileURLToPath} from 'node:url';

const site = fileURLToPath(new URL('..', import.meta.url));
const folders = ['docs', 'changelog', 'src/pages'];

function mdxFiles(folder) {
  const out = [];
  if (!existsSync(folder)) return out;
  for (const name of readdirSync(folder)) {
    const path = join(folder, name);
    if (statSync(path).isDirectory()) out.push(...mdxFiles(path));
    else if (name.endsWith('.mdx')) out.push(path);
  }
  return out;
}

test('every Screenshot picture exists', () => {
  const missing = [];
  for (const file of folders.flatMap((folder) => mdxFiles(join(site, folder)))) {
    const text = readFileSync(file, 'utf8');
    for (const tag of text.matchAll(/<Screenshot\b[^>]*>/g)) {
      for (const prop of tag[0].matchAll(/\b(src|dark)="([^"]+)"/g)) {
        if (!existsSync(join(site, 'static', 'img', prop[2]))) {
          missing.push(`${relative(site, file)}: ${prop[1]}="${prop[2]}" (no static/img/${prop[2]})`);
        }
      }
    }
  }
  assert.deepEqual(missing, [], `Missing pictures:\n${missing.join('\n')}`);
});
