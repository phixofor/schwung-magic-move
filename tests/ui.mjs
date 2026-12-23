/* node tests/ui.mjs path/to/schwung/src/ [FILE: the screen with the code is written there]
 * The real ui.js against a made-up Schwung. */
import fs from 'fs'; import assert from 'assert'; import os from 'os';
const [, , R, SHOT] = process.argv; let T, said, lines, exits, live, corun, overlay, state, params, move, addr, px;
Date.now = () => T;
const W = s => s.length * 6;
Object.assign(globalThis, {
    clear_screen() { lines = []; px = Array.from({ length: 64 }, () => new Uint8Array(128)); }, text_width: W,
    print(x, y, s) { assert(typeof s === 'string' && !/undefined|NaN|null/.test(s), 'prints ' + s); assert(x >= 0 && x + W(s) <= 130 && y >= 0 && y <= 56, 'off screen: ' + s + ' at ' + x + ',' + y); lines.push(s); },
    fill_rect(x, y, w, h, c) { assert([x, y, w, h].every(Number.isInteger) && x >= 0 && y >= 0 && w > 0 && h > 0 && x + w <= 128 && y + h <= 64, 'off screen ' + [x, y, w, h]); for (let j = y; j < y + h; j++) px[j].fill(c, x, x + w); }, draw_rect(x, y, w, h) { assert(x >= 0 && y >= 0 && x + w <= 128 && y + h <= 64); },
    host_read_file: () => null, host_exit_module() { exits++; onUnload(); }, shadow_request_exit() {}, host_send_screenreader(t) { said.push(t); }, host_announce_screenreader(t) { said.push(t); },
    host_module_set_param_blocking(k, v) { assert.equal(typeof v, 'string'); params[k] = v; return true; }, host_module_get_param: () => state, host_get_device_ip: () => addr, host_get_move_info: () => move,
    stay_in_shadow_get: () => live[0], stay_in_shadow_set_shm(v) { live[0] = v; }, shadow_ui_trigger_get: () => live[1], shadow_ui_trigger_set_shm(v) { live[1] = v; },
    shadow_corun_begin_cede(t, id, cede) { corun = cede; }, shadow_corun_set_led_cede_mask() {}, shadow_corun_state: () => ({ keep_mask: 1 }), shadow_corun_overlay(on) { overlay = on; },
    CORUN_TARGET_MOVE_NATIVE: 2, CORUN_F_OWN_BACK: 1, CORUN_GRP_TRANSPORT: 0xE000, CORUN_GRP_EDIT: 0xF << 18, CORUN_GRP_NAV: 0xF << 22
});
['OLED', 'PADS', 'STEPS', '', 'JOG', 'TRACK_BUTTONS', 'KNOBS', 'MASTER', 'SHIFT', 'BACK', 'MENU', 'TOUCH', 'MUTE'].forEach((n, i) => { globalThis['CORUN_GRP_' + n] = 1 << i; });
const tmp = os.tmpdir() + '/magic_ui_' + process.pid + '.mjs'; fs.writeFileSync(tmp, fs.readFileSync(new URL('../magic-move/ui.js', import.meta.url), 'utf8').replaceAll('/data/UserData/schwung/shared/', R + 'shared/').replace('qrFor(PAGE', 'seen(qrFor)(PAGE')); await import(tmp); fs.unlinkSync(tmp);
let code; globalThis.seen = f => u => { code = u; return f(u); };
const read = new Function('location', fs.readFileSync(new URL('../docs/index.html', import.meta.url), 'utf8').match(/let moves = \[\];\n.*\n/)[0] + 'return moves;');       /* the page's own reading of it */
const run = ms => { for (let i = 0; i < ms; i += 10) { T += 10; if (!exits) tick(); } }, shown = () => lines.join('|'), cc = (n, v) => onMidiMessageInternal([0xB0, n, v]);
live = [1, 2];
const open = o => { globalThis.onUnload(); T = 1e6; said = []; lines = []; exits = 0; live = [1, 2]; params = {}; state = '1 0 0 0 0 0 0'; move = { valid: true, rootNote: 2, scale: 'Minor' }; addr = '192.168.1.50'; o?.(); init(); run(200); };
let n = 0, bad = 0; const t = (name, f) => { try { f(); n++; console.log('ok  ', name); } catch (e) { bad++; console.log('FAIL', name, '|', e.message.split('\n').slice(0, 3).join(' ')); } };

t('shows the code, and the page reads the same address in it', () => { for (const ip of ['10.0.0.5', '192.168.1.50', '192.168.100.200', '255.255.255.255']) { open(() => { addr = ip; }); assert(/Scan with/.test(shown())); assert.deepEqual(read(new URL(code)), [ip]); assert.equal(px.flat().length, 64); assert(px.some(r => r.some(v => v))); if (SHOT && ip === '192.168.100.200') fs.writeFileSync(SHOT, 'P1\n128 64\n' + px.map(r => [...r].map(v => 1 - v).join(' ')).join('\n')); } });
t('tells dsp.so the key of the set', () => { open(); assert.equal(params.key, '2 ' + [2, 4, 5, 7, 9, 10, 0].reduce((b, n) => b | 1 << n, 0)); move = { valid: true, rootNote: 0, scale: 'Pelog Selisir' }; run(1100); assert.equal(params.key, '0 4095'); move = null; run(1100); assert.equal(params.key, '0 4095'); });
t('no network, port in use, no certificate, not loaded, old Schwung: says so', () => { open(() => { addr = ''; }); assert(/No network/.test(shown())); open(() => { state = '2 0 0 0 0 0 0'; }); assert(/in use/.test(shown())); open(() => { state = '3 0 0 0 0 0 0'; }); assert(/Can't start/.test(shown())); open(() => { state = '0 0 0 0 0 0 0'; }); assert(/One moment/.test(shown())); open(() => { state = null; }); assert(/Loading/.test(shown())); run(5200); assert(/didn't load/.test(shown())); const f = globalThis.shadow_corun_begin_cede; delete globalThis.shadow_corun_begin_cede; open(); globalThis.shadow_corun_begin_cede = f; assert(/Update Schwung/.test(shown())); cc(51, 127); assert.equal(exits, 1); });
t('the hand, everywhere it can be', () => { open(); for (const th of [0, 1]) for (const x of [-100, -37, 0, 100]) for (const y of [0, 50, 100]) for (const s of [0, 40, 100]) for (const p of [360, 570, 693, 810, 960]) { state = `1 1 ${th} ${x} ${y} ${s} ${p}`; run(120); assert(shown().includes(th ? 'Theremin' : 'Effects')); } state = '1 1 1 0 0 0 690'; run(120); assert(lines.includes('A'), shown()); assert(said.includes('Phone connected')); state = '1 0 0 0 0 0 690'; run(120); assert(/Scan/.test(shown())); });
t('shares Move, and leaves things as they were', () => { open(); assert(!(corun & (1 | 1 << 8 | 1 << 9)), 'the screen, Shift and Back are ours'); assert(corun & 2 && corun & 4 && corun & 1 << 4 && corun & 1 << 6 && corun & 1 << 7, 'the rest is Move\'s'); assert.deepEqual(live, [0, 1]); cc(49, 127); assert.equal(overlay, 0); cc(49, 0); assert.equal(overlay, 1); cc(51, 127); assert.equal(exits, 1); assert.deepEqual(live, [1, 2]); });
console.log(n, 'passed', bad, 'failed'); process.exit(bad ? 1 : 0);
