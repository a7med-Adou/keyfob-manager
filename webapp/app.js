/*
 * app.js - KeyFob Manager (WebHID companion app).
 *
 * Protocol: KFP v1 (see ../docs/protocol.md). Kept in sync with
 * common/keyfob_protocol.h and host/keyfobctl.py.
 */
'use strict';

/* ------------------------------------------------------------------ */
/* Protocol constants (KFP v1)                                        */
/* ------------------------------------------------------------------ */
const PROTO = {
  USAGE_PAGE: 0xFF60,
  USAGE: 0x61,
  REPORT: 64,
  PAYLOAD: 59,
  CID: 0xFFFFFFFF,
  SEQ_INIT: 0x80,
  CMD: {
    PING: 0x01, INFO: 0x02, MEMORY: 0x03, REBOOT: 0x04, REBOOT_BOOTSEL: 0x05,
    SET_TIME: 0x06, GET_TIME: 0x07, GET_CONFIG: 0x08, SET_CONFIG: 0x09,
    GET_STATE: 0x0A, PIN_SET: 0x0B, PIN_CHANGE: 0x0C, PIN_VERIFY: 0x0D,
    LOCK: 0x0E, SLOT_GET: 0x0F, SLOT_SET: 0x10, SLOT_CLEAR: 0x11,
    SLOT_TYPE: 0x12, CHALRESP: 0x13, OATH_LIST: 0x14, OATH_ADD: 0x15,
    OATH_DEL: 0x16, OATH_CODE: 0x17, FACTORY_RESET: 0x1A,
  },
  STATUS: {
    0x00: 'OK', 0x01: 'invalid command', 0x02: 'bad length',
    0x03: 'PIN required (locked)', 0x04: 'wrong PIN', 0x05: 'PIN already set',
    0x06: 'no PIN set', 0x07: 'device busy', 0x08: 'touch timeout',
    0x09: 'no slot / unknown account', 0x0A: 'list full',
    0x0B: 'storage error', 0x0C: 'keyboard interface disabled',
    0x7F: 'internal error',
  },
  CONFIG_SIZE: 40,
  SLOT_SIZE: 73,   /* packed kfp_slot_t: 4x u8 + u32 + u8 + secret[64] */
  OATH_SIZE: 109,  /* packed kfp_oath_t: label[32] + 4x u8 + u64 + u8 + secret[64] */
  NAME_MAX: 32,
  SECRET_MAX: 64,
  LABEL_MAX: 32,
  SLOT_TYPES: ['empty', 'static password', 'HOTP', 'challenge-response'],
};

/* ------------------------------------------------------------------ */
/* Small helpers                                                      */
/* ------------------------------------------------------------------ */
const $ = (id) => document.getElementById(id);

function log(msg, cls = '') {
  const el = $('log');
  const t = new Date().toISOString().slice(11, 19);
  el.textContent += `[${t}] ${msg}\n`;
  el.scrollTop = el.scrollHeight;
  console.log(`[keyfob] ${msg}`);
}

function modal(title, text) {
  $('modal-title').textContent = title;
  $('modal-text').textContent = text;
  $('modal').showModal();
}

function statusText(code) {
  return PROTO.STATUS[code] ?? `status 0x${code.toString(16).padStart(2, '0')}`;
}

function assertOk(resp, what) {
  if (resp.status !== 0x00) throw new Error(`${what}: ${statusText(resp.status)}`);
  return resp.data;
}

function bytesToText(b, off, max) {
  let end = off;
  const stop = Math.min(off + max, b.length);
  while (end < stop && b[end] !== 0) end++;
  return new TextDecoder().decode(b.subarray(off, end));
}

function textToBytes(s, len) {
  const out = new Uint8Array(len);
  const enc = new TextEncoder().encode(s);
  out.set(enc.subarray(0, Math.min(enc.length, len - 1)));
  return out;
}

function hexToBytes(s) {
  const clean = s.replace(/[^0-9a-fA-F]/g, '');
  if (clean.length % 2) throw new Error('hex string has odd length');
  const out = new Uint8Array(clean.length / 2);
  for (let i = 0; i < out.length; i++) out[i] = parseInt(clean.substring(i * 2, i * 2 + 2), 16);
  return out;
}

const B32 = 'ABCDEFGHIJKLMNOPQRSTUVWXYZ234567';
function base32ToBytes(s) {
  const clean = s.toUpperCase().replace(/[^A-Z2-7]/g, '');
  let bits = 0, value = 0;
  const out = [];
  for (const ch of clean) {
    value = (value << 5) | B32.indexOf(ch);
    bits += 5;
    if (bits >= 8) {
      out.push((value >>> (bits - 8)) & 0xFF);
      bits -= 8;
    }
  }
  return new Uint8Array(out);
}

function parseSecret(s) {
  if (!s || !s.trim()) throw new Error('secret is empty');
  return /^[0-9a-fA-F]+$/.test(s.replace(/\s+/g, '')) && !/[^0-9a-fA-F\s]/.test(s)
    ? hexToBytes(s)
    : base32ToBytes(s);
}

function fmtBytes(n) {
  if (n >= 1024) return `${(n / 1024).toFixed(1)} KiB`;
  return `${n} B`;
}

/* ------------------------------------------------------------------ */
/* Device transport                                                   */
/* ------------------------------------------------------------------ */
class KeyFob {
  constructor() {
    this.dev = null;
    this.rx = null;          /* in-progress received message */
    this.pending = [];       /* FIFO of {resolve, reject} waiting for responses */
    this.txSeq = 0;
  }

  get connected() { return !!this.dev && this.dev.opened; }

  async connect() {
    /* Prefer an already-granted device (Electron auto-grants via permission
       handler; browsers keep granted devices after the first pairing). */
    let devices = (await navigator.hid.getDevices())
      .filter(d => d.collections.some(c =>
        c.usagePage === PROTO.USAGE_PAGE && c.usage === PROTO.USAGE));
    if (!devices.length) {
      devices = await navigator.hid.requestDevice({
        filters: [{ usagePage: PROTO.USAGE_PAGE, usage: PROTO.USAGE }],
      });
    }
    if (!devices.length) throw new Error('no device selected');
    this.dev = devices[0];
    this.dev.addEventListener('inputreport', (e) => this._onReport(e));
    await this.dev.open();
    log(`connected: ${this.dev.productName || 'KeyFob'} (serial ${this.dev.productSerial ?? 'n/a'})`);
  }

  async disconnect() {
    if (this.dev?.opened) await this.dev.close();
    this.dev = null;
    this.rx = null;
    for (const p of this.pending) {
      clearTimeout(p.timer);
      p.reject(new Error('device disconnected'));
    }
    this.pending = [];
  }

  _onReport(e) {
    const data = new Uint8Array(e.data.buffer);
    const seq = data[4];
    const payload = data.subarray(5);
    if (seq & PROTO.SEQ_INIT) {
      if (this.pending.length === 0) return;  /* unsolicited */
      const len = payload[1] | (payload[2] << 8);
      this.rx = {
        expect: 3 + len,               /* STATUS | LEN | DATA */
        buf: payload.slice(0, 3 + len),
        seq: seq & 0x7F,
      };
    } else if (this.rx) {
      const take = Math.min(payload.length, this.rx.expect - this.rx.buf.length);
      const merged = new Uint8Array(this.rx.buf.length + take);
      merged.set(this.rx.buf);
      merged.set(payload.subarray(0, take), this.rx.buf.length);
      this.rx.buf = merged;
    } else {
      return;
    }
    if (this.rx.buf.length >= this.rx.expect) this._deliver();
  }

  _deliver() {
    if (!this.rx) return;
    const buf = this.rx.buf;
    this.rx = null;
    const p = this.pending.shift();
    if (!p) { log('unsolicited response received'); return; }
    clearTimeout(p.timer);
    p.resolve({ status: buf[0], data: buf.slice(3) });
  }

  async _send(cmd, payload = new Uint8Array(0), timeoutMs = 35000) {
    if (!this.connected) throw new Error('not connected');
    const msg = new Uint8Array(3 + payload.length);
    msg[0] = cmd;
    msg[1] = payload.length & 0xFF;
    msg[2] = payload.length >> 8;
    msg.set(payload, 3);

    const seq = this.txSeq++ & 0x7F;
    for (let off = 0; off < msg.length || off === 0; off += PROTO.PAYLOAD) {
      const report = new Uint8Array(PROTO.REPORT);
      const dv = new DataView(report.buffer);
      dv.setUint32(0, PROTO.CID, true);
      report[4] = off === 0 ? (PROTO.SEQ_INIT | seq) : seq;
      const take = Math.min(PROTO.PAYLOAD, msg.length - off);
      if (take > 0) report.set(msg.subarray(off, off + take), 5);
      await this.dev.sendReport(0, report);
      if (take <= 0 || off + take >= msg.length) break;
    }
    return new Promise((resolve, reject) => {
      const entry = { resolve, reject, timer: null };
      /* Never leave a command hanging forever if the device stops responding
         (e.g. it rebooted): reject after the timeout and drop the entry. */
      entry.timer = setTimeout(() => {
        const i = this.pending.indexOf(entry);
        if (i >= 0) this.pending.splice(i, 1);
        reject(new Error(`timeout waiting for response to command 0x${cmd.toString(16).padStart(2, '0')}`));
      }, timeoutMs);
      this.pending.push(entry);
    });
  }

  /* ---- typed command helpers ---- */
  async ping(data = new Uint8Array(4).fill(0xAA)) {
    return this._send(PROTO.CMD.PING, data);
  }
  async info() { return assertOk(await this._send(PROTO.CMD.INFO), 'INFO'); }
  async memory() { return assertOk(await this._send(PROTO.CMD.MEMORY), 'MEMORY'); }
  async getState() { return assertOk(await this._send(PROTO.CMD.GET_STATE), 'STATE'); }
  async getConfig() { return assertOk(await this._send(PROTO.CMD.GET_CONFIG), 'CONFIG'); }
  async setConfig(cfg) {
    return assertOk(await this._send(PROTO.CMD.SET_CONFIG, cfg), 'SET_CONFIG');
  }
  async getTime() { return assertOk(await this._send(PROTO.CMD.GET_TIME), 'GET_TIME'); }
  async setTime(unixSeconds) {
    const p = new Uint8Array(8);
    new DataView(p.buffer).setBigUint64(0, BigInt(unixSeconds), true);
    return assertOk(await this._send(PROTO.CMD.SET_TIME, p), 'SET_TIME');
  }
  async rebootBootsel() {
    const r = await this._send(PROTO.CMD.REBOOT_BOOTSEL);
    if (r.status === 0) return;
    throw new Error(statusText(r.status));
  }
  async pinSet(pin) {
    /* 65 bytes: up to 64 PIN chars + NUL (KFP_PIN_MAX = 64) */
    return assertOk(await this._send(PROTO.CMD.PIN_SET, textToBytes(pin, 65)), 'PIN_SET');
  }
  async pinChange(oldPin, newPin) {
    const p = new Uint8Array(130);
    p.set(textToBytes(oldPin, 65), 0);
    p.set(textToBytes(newPin, 65), 65);
    return assertOk(await this._send(PROTO.CMD.PIN_CHANGE, p), 'PIN_CHANGE');
  }
  async pinVerify(pin) {
    return this._send(PROTO.CMD.PIN_VERIFY, textToBytes(pin, 65));
  }
  async lock() { return assertOk(await this._send(PROTO.CMD.LOCK), 'LOCK'); }
  async slotGet(index) {
    const r = assertOk(await this._send(PROTO.CMD.SLOT_GET, new Uint8Array([index])), 'SLOT_GET');
    return { type: r[1], require_touch: r[2], counter: DataViewGet32(r, 4) };
  }
  async slotSet(slot) { /* slot = {index,type,require_touch,counter,secret} */
    const p = new Uint8Array(PROTO.SLOT_SIZE);
    p[0] = slot.index; p[1] = slot.type; p[2] = slot.require_touch ? 1 : 0;
    new DataView(p.buffer).setUint32(4, slot.counter || 0, true);
    p[8] = slot.secret.length;
    p.set(slot.secret, 9);
    return assertOk(await this._send(PROTO.CMD.SLOT_SET, p), 'SLOT_SET');
  }
  async slotClear(index) {
    return assertOk(await this._send(PROTO.CMD.SLOT_CLEAR, new Uint8Array([index])), 'SLOT_CLEAR');
  }
  async slotType(index) {
    return assertOk(await this._send(PROTO.CMD.SLOT_TYPE, new Uint8Array([index])), 'SLOT_TYPE');
  }
  async chalresp(index, challenge, touch) {
    const p = new Uint8Array(4 + challenge.length);
    p[0] = index; p[1] = touch ? 1 : 0;
    p.set(challenge, 4);
    return assertOk(await this._send(PROTO.CMD.CHALRESP, p), 'CHALRESP');
  }
  async oathList() {
    const r = assertOk(await this._send(PROTO.CMD.OATH_LIST), 'OATH_LIST');
    const count = r[0];
    const out = [];
    for (let i = 0; i < count; i++) {
      const off = 1 + i * (PROTO.LABEL_MAX + 3);
      out.push({
        index: i,
        label: bytesToText(r, off, PROTO.LABEL_MAX),
        kind: r[off + PROTO.LABEL_MAX],
        digits: r[off + PROTO.LABEL_MAX + 1],
        period: r[off + PROTO.LABEL_MAX + 2],
      });
    }
    return out;
  }
  async oathAdd(entry) { /* {label,kind,algo,digits,period,counter,secret} */
    const p = new Uint8Array(PROTO.OATH_SIZE);
    p.set(textToBytes(entry.label, PROTO.LABEL_MAX), 0);
    p[32] = entry.kind; p[33] = entry.algo; p[34] = entry.digits; p[35] = entry.period;
    new DataView(p.buffer).setBigUint64(36, BigInt(entry.counter || 0), true);
    p[44] = entry.secret.length;
    p.set(entry.secret, 45);
    return assertOk(await this._send(PROTO.CMD.OATH_ADD, p), 'OATH_ADD');
  }
  async oathDel(label) {
    return assertOk(await this._send(PROTO.CMD.OATH_DEL, textToBytes(label, PROTO.LABEL_MAX)), 'OATH_DEL');
  }
  async oathCode(label) {
    const r = assertOk(await this._send(PROTO.CMD.OATH_CODE, textToBytes(label, PROTO.LABEL_MAX)), 'OATH_CODE');
    return { kind: r[0], code: bytesToText(r, 1, 9) };
  }
  async factoryReset() {
    /* touch wait can take up to 30 s on the device */
    return assertOk(await this._send(PROTO.CMD.FACTORY_RESET, new Uint8Array([0x5A]), 45000), 'FACTORY_RESET');
  }
}

function DataViewGet32(b, off) {
  return b[off] | (b[off + 1] << 8) | (b[off + 2] << 16) | (b[off + 3] << 24);
}

const device = new KeyFob();

/* ------------------------------------------------------------------ */
/* UI                                                                 */
/* ------------------------------------------------------------------ */
function setConn(state, label) {
  $('dot').className = `dot ${state}`;
  $('conn-label').textContent = label;
  $('btn-connect').disabled = state === 'on';
  $('btn-disconnect').disabled = state !== 'on';
}

function requireConnected() {
  if (!device.connected) throw new Error('device not connected');
}

/* ---- tabs ---- */
for (const btn of $('tabs').querySelectorAll('button')) {
  btn.addEventListener('click', () => {
    for (const b of $('tabs').querySelectorAll('button')) b.classList.toggle('active', b === btn);
    for (const t of document.querySelectorAll('.tab')) {
      t.classList.toggle('active', t.id === `tab-${btn.dataset.tab}`);
    }
  });
}

/* ---- connect / disconnect ---- */
$('btn-connect').addEventListener('click', async () => {
  if (!('hid' in navigator)) {
    modal('WebHID unavailable', 'This app needs a Chromium-based browser (Chrome/Edge) with WebHID. Firefox and Safari do not support WebHID.');
    return;
  }
  try {
    setConn('busy', 'Connecting…');
    await device.connect();
    setConn('on', 'Device detected');
    await refreshHome();
    await loadConfig();
    await refreshState();
    await refreshSlots();
    await refreshOath();
  } catch (err) {
    setConn('off', 'Disconnected');
    log(`connect failed: ${err.message}`);
    modal('Connect failed', String(err.message || err));
  }
});

$('btn-disconnect').addEventListener('click', async () => {
  await device.disconnect();
  setConn('off', 'Disconnected');
  log('disconnected');
});

/* ---- home ---- */
async function refreshHome() {
  requireConnected();
  const info = deviceParseInfo(await device.info());
  $('d-type').textContent = 'KEYFOB';
  $('d-product').textContent = info.product;
  $('d-platform').textContent = info.platform;
  $('d-version').textContent = info.version;
  $('d-serial').textContent = info.serial;
  $('d-pinset').textContent = info.pinSet ? 'yes' : 'no';

  const mem = await device.memory();
  $('d-mem-total').textContent = fmtBytes(DataViewGet32(mem, 0));
  $('d-mem-used').textContent = fmtBytes(DataViewGet32(mem, 4));
  $('d-mem-free').textContent = fmtBytes(DataViewGet32(mem, 8));
  $('d-mem-files').textContent = String(DataViewGet32(mem, 12));
}

function deviceParseInfo(d) {
  const dv = new DataView(d.buffer, d.byteOffset, d.byteLength);
  return {
    protoVer: dv.getUint16(0, true),
    fwVer: dv.getUint16(2, true),
    product: bytesToText(d, 4, 16),
    platform: bytesToText(d, 20, 8),
    serial: bytesToText(d, 28, 16),
    pinSet: (dv.getUint32(44, true) & 0x01) !== 0,
  };
}

async function syncTime() {
  requireConnected();
  await device.setTime(Math.floor(Date.now() / 1000));
  const t = await device.getTime();
  const secs = Number(new DataView(t.buffer, t.byteOffset, 8).getBigUint64(0, true));
  $('d-time').textContent = new Date(secs * 1000).toISOString().replace('T', ' ').slice(0, 19) + ' UTC';
  log('device time synced');
}
$('btn-sync-time').addEventListener('click', () => guard(syncTime));
$('btn-bootsel').addEventListener('click', async () => {
  requireConnected();
  if (!confirm('Reboot the device to BOOTSEL? It will disconnect and appear as a USB drive named RP2350.')) return;
  await guard(() => device.rebootBootsel(), false);
  setConn('off', 'Device rebooting (BOOTSEL)');
  log('device rebooted to BOOTSEL');
});

/* ---- configuration ---- */
async function loadConfig() {
  requireConnected();
  const c = await device.getConfig();
  $('c-bright').value = c[4];
  $('c-steady').checked = (c[5] & 0x01) !== 0;
  $('c-kbd').checked = (c[5] & 0x04) !== 0;
  $('c-timeout').value = c[6];
  $('c-name').value = bytesToText(c, 8, PROTO.NAME_MAX);
}

$('btn-apply-config').addEventListener('click', () => guard(async () => {
  requireConnected();
  if (!await stateUnlocked()) {
    modal('Locked', 'Unlock the device with its PIN before applying configuration.');
    return;
  }
  const name = $('c-name').value || 'KeyFob';
  const timeout = Math.min(60, Math.max(1, parseInt($('c-timeout').value, 10) || 15));
  const bright = Math.min(15, Math.max(0, parseInt($('c-bright').value, 10) || 0));
  const flags = ($('c-steady').checked ? 0x01 : 0) | ($('c-kbd').checked ? 0x04 : 0);
  const mask = 0x01 | 0x02 | 0x04 | 0x08;
  const cfg = new Uint8Array(PROTO.CONFIG_SIZE);
  const dv = new DataView(cfg.buffer);
  dv.setUint32(0, mask, true);
  cfg[4] = bright;
  cfg[5] = flags;
  cfg[6] = timeout;
  cfg.set(textToBytes(name, PROTO.NAME_MAX), 8);
  await device.setConfig(cfg);
  log('configuration applied (commissioned)');
  modal('Configuration', 'Configuration applied and stored persistently.');
}));

/* ---- security ---- */
async function stateUnlocked() {
  const s = await device.getState();
  /* s[1] = pin_set, s[0] = locked. A device with no PIN configured is open
     for management even though it starts out "not unlocked". */
  return s[1] === 0 || s[0] === 0;
}

async function refreshState() {
  if (!device.connected) { $('s-locked').textContent = '—'; return; }
  try {
    const s = await device.getState();
    $('s-locked').textContent = s[1] === 0 ? 'no PIN set' : (s[0] ? 'yes' : 'no');
    $('s-retries').textContent = String(s[2]);
  } catch (e) {
    log(`state refresh failed: ${e.message}`);
  }
}
$('btn-refresh-state').addEventListener('click', () => guard(refreshState));

$('btn-pin-set').addEventListener('click', () => guard(async () => {
  requireConnected();
  const a = $('pin-new').value, b = $('pin-new2').value;
  if (a.length < 4 || a.length > 64) throw new Error('PIN must be 4–64 characters');
  if (a !== b) throw new Error('PINs do not match');
  await device.pinSet(a);
  log('PIN set; device unlocked');
  modal('PIN', 'PIN set. Keep it safe — after 8 wrong attempts the device locks until a factory reset.');
}));

$('btn-pin-change').addEventListener('click', () => guard(async () => {
  requireConnected();
  const o = $('pin-old').value, n = $('pin-chnew').value;
  if (n.length < 4 || n.length > 64) throw new Error('new PIN must be 4–64 characters');
  await device.pinChange(o, n);
  log('PIN changed');
  modal('PIN', 'PIN changed.');
}));

$('btn-pin-verify').addEventListener('click', () => guard(async () => {
  requireConnected();
  const r = await device.pinVerify($('pin-verify').value);
  if (r.status === 0) {
    log('PIN verified; unlocked');
    $('pin-verify').value = '';
    modal('Unlock', 'Device unlocked.');
  } else if (r.status === 0x04) {
    throw new Error(`wrong PIN (${r.data[0] ?? '?'} retries left)`);
  } else {
    throw new Error(statusText(r.status));
  }
}));

$('btn-lock').addEventListener('click', () => guard(async () => {
  requireConnected();
  await device.lock();
  log('locked');
}));

$('reset-confirm').addEventListener('change', (e) => {
  $('btn-factory-reset').disabled = !e.target.checked;
});
$('btn-factory-reset').addEventListener('click', () => guard(async () => {
  requireConnected();
  log('factory reset: touch the presence contact (GP8↔GND) within 30 s…');
  await device.factoryReset();
  log('factory reset complete');
  modal('Factory reset', 'All secrets erased.');
}));

/* ---- slots ---- */
const SLOT_FIELDS = {
  1: 'password', 2: 'hotp', 3: 'chalresp',
};

async function refreshSlots() {
  requireConnected();
  const host = $('slots');
  host.textContent = '';
  for (let i = 0; i < 4; i++) {
    const s = await device.slotGet(i);
    const div = document.createElement('div');
    div.className = 'slot';
    div.dataset.index = String(i);
    div.innerHTML = `
      <h3>Slot ${i + 1} — ${PROTO.SLOT_TYPES[s.type]}</h3>
      <div class="row">
        <label>Type
          <select class="s-type">
            <option value="0">empty</option>
            <option value="1">static password</option>
            <option value="2">HOTP</option>
            <option value="3">challenge-response</option>
          </select>
        </label>
        <label class="chk" style="flex:0"><input type="checkbox" class="s-touch"> require touch</label>
      </div>
      <div class="row s-body"></div>
      <div class="row">
        <button class="s-save">Save</button>
        <button class="s-clear">Clear</button>
        <button class="s-type-btn">Type now</button>
        <button class="s-chal">Test challenge-response</button>
      </div>`;
    const sel = div.querySelector('.s-type');
    sel.value = String(s.type);
    renderSlotBody(div, s.type, s);
    sel.addEventListener('change', () => renderSlotBody(div, parseInt(sel.value, 10), null));
    div.querySelector('.s-save').addEventListener('click', () => guard(() => saveSlot(div)));
    div.querySelector('.s-clear').addEventListener('click', () => guard(async () => {
      requireConnected();
      if (!await stateUnlocked()) throw new Error('device locked: verify the PIN first');
      await device.slotClear(i);
      log(`slot ${i + 1} cleared`);
      await refreshSlots();
    }));
    div.querySelector('.s-type-btn').addEventListener('click', () => guard(async () => {
      requireConnected();
      await device.slotType(i);
      log(`slot ${i + 1}: typing…`);
    }));
    div.querySelector('.s-chal').addEventListener('click', () => guard(async () => {
      requireConnected();
      const challenge = crypto.getRandomValues(new Uint8Array(32));
      log(`slot ${i + 1}: sending 32-byte challenge${'…'}`);
      const resp = await device.chalresp(i, challenge, false);
      log(`slot ${i + 1} response (HMAC-SHA256): ${Array.from(resp, (b) => b.toString(16).padStart(2, '0')).join('')}`);
      modal('Challenge-response', 'The device returned the HMAC-SHA256 response. Your application must verify it against its own copy of the slot secret.');
    }));
    host.appendChild(div);
  }
}

function renderSlotBody(div, type, s) {
  const body = div.querySelector('.s-body');
  body.textContent = '';
  if (type === 0) return;
  if (type === 1) {
    body.innerHTML = `<label style="flex:2">Password (typed when triggered)
      <input class="s-secret-text" maxlength="63" type="text"></label>`;
  } else if (type === 2) {
    body.innerHTML = `
      <label style="flex:2">Secret (Base32/hex, ≥16 bytes)
        <input class="s-secret" placeholder="JBSWY3DPEHPK3PXP"></label>
      <label>Counter<input class="s-counter" type="number" min="0" value="0"></label>`;
  } else if (type === 3) {
    body.innerHTML = `<label style="flex:2">Key (hex, ≥16 bytes; never readable afterwards)
      <input class="s-secret" placeholder="0011…ff"></label>`;
  }
  if (s) {
    if (type === 1 && body.querySelector('.s-secret-text')) {
      body.querySelector('.s-secret-text').placeholder = s.type === 1 ? '(stored, not shown)' : '';
    }
    if (type === 2) body.querySelector('.s-counter').value = String(s.counter);
    div.querySelector('.s-touch').checked = s.require_touch === 1;
  }
}

async function saveSlot(div) {
  requireConnected();
  if (!await stateUnlocked()) throw new Error('device locked: verify the PIN first');
  const index = parseInt(div.dataset.index, 10);
  const type = parseInt(div.querySelector('.s-type').value, 10);
  const touch = div.querySelector('.s-touch').checked ? 1 : 0;
  if (type === 0) {
    await device.slotClear(index);
    log(`slot ${index + 1} set to empty`);
  } else {
    let secret;
    let counter = 0;
    if (type === 1) {
      const pw = div.querySelector('.s-secret-text').value;
      if (!pw) throw new Error('password is empty');
      secret = new TextEncoder().encode(pw);
    } else {
      secret = parseSecret(div.querySelector('.s-secret').value);
      if (secret.length > PROTO.SECRET_MAX) throw new Error('secret too long (max 64 bytes)');
      if (secret.length < 16) throw new Error(type === 2 ? 'HOTP secret must be ≥16 bytes' : 'key must be ≥16 bytes');
      if (type === 2) counter = parseInt(div.querySelector('.s-counter').value, 10) || 0;
    }
    await device.slotSet({ index, type, require_touch: touch, counter, secret });
    log(`slot ${index + 1} saved as ${PROTO.SLOT_TYPES[type]}`);
  }
  await refreshSlots();
}
$('btn-add-slot').addEventListener('click', () => {
  log('use each slot card’s Save button to store its configuration');
});

/* ---- oath ---- */
async function refreshOath() {
  requireConnected();
  const list = await device.oathList();
  const body = $('oath-body');
  body.textContent = '';
  for (const acc of list) {
    const tr = document.createElement('tr');
    tr.innerHTML = `
      <td></td>
      <td>${acc.kind === 0 ? 'TOTP' : 'HOTP'}</td>
      <td>${acc.digits}</td>
      <td class="code">—</td>
      <td><button class="o-del">Delete</button></td>`;
    tr.children[0].textContent = acc.label;
    tr.querySelector('.o-del').addEventListener('click', () => guard(async () => {
      requireConnected();
      if (!await stateUnlocked()) throw new Error('device locked: verify the PIN first');
      await device.oathDel(acc.label);
      log(`account deleted: ${acc.label}`);
      await refreshOath();
    }));
    body.appendChild(tr);
  }
  if (!list.length) {
    const tr = document.createElement('tr');
    tr.innerHTML = '<td colspan="5" class="hint">No accounts stored.</td>';
    body.appendChild(tr);
  }
}
$('btn-oath-refresh').addEventListener('click', () => guard(refreshOath));
$('btn-oath-codes').addEventListener('click', () => guard(async () => {
  requireConnected();
  const rows = $('oath-body').querySelectorAll('tr');
  for (const tr of rows) {
    const label = tr.children[0].textContent;
    if (!label) continue;
    try {
      const r = await device.oathCode(label);
      tr.querySelector('.code').textContent = r.code;
    } catch (e) {
      tr.querySelector('.code').textContent = 'error';
      log(`${label}: ${e.message}`);
    }
  }
}));

$('btn-oath-add').addEventListener('click', () => guard(async () => {
  requireConnected();
  if (!await stateUnlocked()) throw new Error('device locked: verify the PIN first');
  const label = $('o-label').value.trim();
  if (!label) throw new Error('label is empty');
  const secret = parseSecret($('o-secret').value);
  if (secret.length > PROTO.SECRET_MAX) throw new Error('secret too long (max 64 bytes)');
  await device.oathAdd({
    label,
    kind: parseInt($('o-kind').value, 10),
    algo: parseInt($('o-algo').value, 10),
    digits: parseInt($('o-digits').value, 10),
    period: parseInt($('o-period').value, 10) || 30,
    counter: parseInt($('o-counter').value, 10) || 0,
    secret,
  });
  log(`account added: ${label}`);
  $('o-label').value = '';
  $('o-secret').value = '';
  await refreshOath();
}));

/* ---- misc ---- */
$('btn-clear-log').addEventListener('click', () => { $('log').textContent = ''; });

async function guard(fn, catchIt = true) {
  try {
    await fn();
  } catch (err) {
    log(`error: ${err.message}`);
    if (catchIt) modal('Error', String(err.message || err));
    if (String(err.message).includes('disconnected')) setConn('off', 'Disconnected');
  }
}

setConn('off', 'Disconnected');
log('KeyFob Manager ready. Connect a device to begin.');
