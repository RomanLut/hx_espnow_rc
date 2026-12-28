import assert from 'node:assert/strict';
import {writeFileSync} from 'node:fs';
import {receiverBlock, receiverManifest, randomKey} from './web/receiver.js';

// Check the browser encoder against independent CRC-32 test vectors.
for (const [channel, key, record] of [
  [1, 0, '4858524301010000d6270b68'],
  [3, 12345, '4858524301033930ae4ed243'],
  [13, 65535, '48585243010dffff4dcc37df']
]) {
  const data = receiverBlock(channel, key);
  assert.equal(data.length, 4096);
  assert.equal(Buffer.from(data.subarray(0, 12)).toString('hex'), record);
  assert(data.subarray(12).every(b => b === 255));
}
assert(randomKey() > 0);
if (process.argv[2]) writeFileSync(process.argv[2], receiverBlock(9, 0x1234));
for (const [channel, key] of [[0, 1], [14, 1], [3, -1], [3, 65536], [3, 2.5], [3, NaN]]) {
  assert.throws(() => receiverBlock(channel, key), RangeError);
}
for (const [chipFamily, offset] of [
  ['ESP8266', 0xfb000], ['ESP8266', 0x3fb000], ['ESP32', 0x3ef000], ['ESP32-S3', 0x3ef000]
]) {
  const url = 'https://example.org/firmware/test/manifest.json';
  const parts = [{path: 'firmware.bin', offset: chipFamily === 'ESP8266' ? 0 : 65536}];
  const source = {builds: [{chipFamily, parts}], receiverConfig: {version: 1, offset}};
  const result = receiverManifest(source, url, 9, 0x1234);
  const manifest = await (await fetch(result.href)).json();
  const [fw, config] = manifest.builds[0].parts;
  assert.equal(fw.path, 'https://example.org/firmware/test/firmware.bin');
  assert.equal(config.offset, offset);
  const bytes = await (await fetch(config.path)).arrayBuffer();
  assert.deepEqual(new Uint8Array(bytes), receiverBlock(9, 0x1234));
  result.dispose();
  assert.equal(parts.length, 1);
  assert.equal(parts[0].path, 'firmware.bin');
  source.receiverConfig.offset = 0;
  assert.throws(() => receiverManifest(source, url, 3, 1));
  delete source.receiverConfig;
  assert.throws(() => receiverManifest(source, url, 3, 1));
}
console.log('Receiver settings and installer manifests passed');
