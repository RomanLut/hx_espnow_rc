// Matches HX_ESPNOW_RC_ReceiverSettings.h. Leave the rest of the sector erased.
export function receiverBlock(channel, key) {
  if (!Number.isInteger(channel) || channel < 1 || channel > 13 ||
      !Number.isInteger(key) || key < 0 || key > 65535) {
    throw new RangeError('Select a channel and enter a whole number from 0 to 65535 for the key.');
  }
  const data = new Uint8Array(4096).fill(0xff);
  data.set([0x48, 0x58, 0x52, 0x43, 1, channel, key & 255, key >> 8]);
  let crc = 0xffffffff;
  for (let i = 0; i < 8; ++i) {
    crc ^= data[i];
    for (let bit = 0; bit < 8; ++bit) {
      crc = (crc >>> 1) ^ ((crc & 1) ? 0xedb88320 : 0);
    }
  }
  new DataView(data.buffer).setUint32(8, ~crc, true);
  return data;
}

export function randomKey() {
  const value = new Uint16Array(1);
  do { crypto.getRandomValues(value); } while (!value[0]);
  return value[0];
}

// ESP Web Tools resolves relative paths against the page for blob manifests.
// Make the original firmware URLs absolute and keep the settings local.
export function receiverManifest(source, url, channel, key) {
  const {version, offset} = source.receiverConfig || {};
  const build = source.builds[0];
  const allowed = build.chipFamily === 'ESP8266' ? [0xfb000, 0x3fb000] : [0x3ef000];
  if (version !== 1 || source.builds.length !== 1 || !allowed.includes(offset) ||
      !['ESP8266', 'ESP32', 'ESP32-S3'].includes(build.chipFamily) ||
      !build.parts.length || build.parts.some(p => !(p.offset >= 0 && p.offset < offset))) {
    throw new Error('Unsupported receiver settings layout. Reload the installer and try again.');
  }
  const parts = build.parts.map(p => ({...p, path: new URL(p.path, url).href}));
  const block = new Blob([receiverBlock(channel, key)], {type: 'application/octet-stream'});
  const path = URL.createObjectURL(block);
  parts.push({path, offset});
  const manifest = {...source, builds: [{...build, parts}]};
  const href = URL.createObjectURL(new Blob([JSON.stringify(manifest)], {type: 'application/json'}));
  return {href, dispose() { URL.revokeObjectURL(href); URL.revokeObjectURL(path); }};
}
