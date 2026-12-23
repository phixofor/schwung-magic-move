/*
 * Magic Move -- tilt your phone, and the sound of Move follows.
 *
 *   Scan the code  opens the page on your phone; press Start there
 *   Shift          Move's own, and shows Move's screen while held
 *   Back           leave
 *
 * All the rest is Move's, lights included (Schwung's "co-run"). The page is on the web, and
 * finds Move by the address in the code; dsp.so talks to it and makes the sound. This file
 * shows the code, and what the hand does. Sharing Move like this is learned from SHMOVE by
 * clownbaby.
 */

import { MidiCC, MoveBack, MoveShift } from '/data/UserData/schwung/shared/constants.mjs';
import { announce } from '/data/UserData/schwung/shared/screen_reader.mjs';
import { qrFor, drawQr, QR_SCALE } from '/data/UserData/schwung/shared/connect_screen.mjs';

const PAGE = 'https://phixofor.github.io/schwung-magic-move/', PORT = 7443;
const FEATURES = '/data/UserData/schwung/config/features.json';
const POLL_MS = 40, DRAW_MS = 60, LOOK_MS = 1000, LOAD_MS = 5000;
/* The scales of Move, by the names it gives them. Any other: all twelve notes. */
const SCALES = {
    'major': [0, 2, 4, 5, 7, 9, 11], 'minor': [0, 2, 3, 5, 7, 8, 10], 'dorian': [0, 2, 3, 5, 7, 9, 10], 'mixolydian': [0, 2, 4, 5, 7, 9, 10],
    'lydian': [0, 2, 4, 6, 7, 9, 11], 'phrygian': [0, 1, 3, 5, 7, 8, 10], 'locrian': [0, 1, 3, 5, 6, 8, 10], 'whole tone': [0, 2, 4, 6, 8, 10],
    'minor blues': [0, 3, 5, 6, 7, 10], 'minor pentatonic': [0, 3, 5, 7, 10], 'major pentatonic': [0, 2, 4, 7, 9], 'harmonic minor': [0, 2, 3, 5, 7, 8, 11],
    'harmonic major': [0, 2, 4, 5, 7, 8, 11], 'dorian #4': [0, 2, 3, 6, 7, 9, 10], 'phrygian dominant': [0, 1, 4, 5, 7, 8, 10], 'melodic minor': [0, 2, 3, 5, 7, 9, 11],
    'lydian augmented': [0, 2, 4, 6, 8, 9, 11], 'lydian dominant': [0, 2, 4, 6, 7, 9, 10], 'super locrian': [0, 1, 3, 4, 6, 8, 10], 'bhairav': [0, 1, 4, 5, 7, 8, 11],
    'hungarian minor': [0, 2, 3, 6, 7, 8, 11]
};
const NAMES = ['C', 'C#', 'D', 'Eb', 'E', 'F', 'F#', 'G', 'Ab', 'A', 'Bb', 'B'];

let missing = '', ready = false, loadedBy = 0, told = {}, ip = '';
let server = 0, phone = 0, theremin = 0, x = 0, y = 0, shake = 0, pitch = 0;       /* what dsp.so last said */
let keepMask = 0, moveScreen = false, gestures = null;
let dirty = true, drawnAt = 0, polledAt = 0, lookedAt = 0, left = false;

function tell(k, v) { return host_module_set_param_blocking(k, String(v), 100); }
function tellIfNew(k, v) { if (told[k] !== v && tell(k, v)) told[k] = v; }
function poll() {
    const s = String(host_module_get_param('state') || '').split(' ').map(Number);
    if (s.length !== 7) return false;
    if (s.join() !== [server, phone, theremin, x, y, shake, pitch].join()) dirty = true;
    if (ready && s[1] !== phone) announce(s[1] ? 'Phone connected' : 'Phone gone');
    [server, phone, theremin, x, y, shake, pitch] = s;
    return true;
}
/* The key of the set: root, and its notes as bits. */
function keyOfSet() {
    const m = host_get_move_info(), scale = m && m.valid && m.rootNote >= 0 && SCALES[String(m.scale).toLowerCase().trim()];
    return scale ? m.rootNote + ' ' + scale.reduce((bits, n) => bits | 1 << (n + m.rootNote) % 12, 0) : '0 4095';
}
function look() {
    const now = String(host_get_device_ip() || '');
    if (now !== ip) { ip = now; dirty = true; }
    tellIfNew('key', keyOfSet());
}

/* While a tool is open, Schwung still acts on Track and Menu: one press opens its own pages
 * in place of the tool. Here both should be just Move's. Only the live settings are
 * changed, not the saved ones, and Shift + step 13 still opens the Tools menu. */
function trackIsMoves(on) { if (gestures) shadow_ui_trigger_set_shm(on ? 1 : gestures[1]); }      /* 1 = only with Shift + volume */
function quietGestures() {
    if (gestures || typeof stay_in_shadow_set_shm !== 'function' || typeof shadow_ui_trigger_set_shm !== 'function') return;
    gestures = [stay_in_shadow_get(), shadow_ui_trigger_get()];
    try {                                            /* the live ones may be left over from a crash */
        const saved = JSON.parse(host_read_file(FEATURES)), i = ['long_press', 'shift_vol', 'both'].indexOf(saved.shadow_ui_trigger);
        gestures = [saved.stay_in_shadow !== false, i >= 0 ? i : saved.long_press_shadow === false ? 1 : 2];
    } catch (e) { /* no such file: the live ones it is */ }
    stay_in_shadow_set_shm(0);
    trackIsMoves(true);
}
function restoreGestures() {
    if (!gestures) return;
    stay_in_shadow_set_shm(gestures[0] ? 1 : 0);
    trackIsMoves(false);
    gestures = null;
}

function showMove(on) {
    moveScreen = on;
    dirty = true;
    if (typeof shadow_corun_overlay === 'function') shadow_corun_overlay(on ? 0 : 1, keepMask);
}
/* Move gets everything but these. Shift goes to both, by button_passthrough. */
function share() {
    const all = CORUN_GRP_OLED | CORUN_GRP_PADS | CORUN_GRP_STEPS | CORUN_GRP_JOG | CORUN_GRP_TRACK_BUTTONS |
        CORUN_GRP_KNOBS | CORUN_GRP_MASTER | CORUN_GRP_SHIFT | CORUN_GRP_BACK | CORUN_GRP_MENU | CORUN_GRP_TOUCH |
        CORUN_GRP_MUTE | CORUN_GRP_TRANSPORT | CORUN_GRP_EDIT | CORUN_GRP_NAV;
    const keep = CORUN_GRP_OLED | CORUN_GRP_BACK | CORUN_GRP_SHIFT;
    shadow_corun_begin_cede(CORUN_TARGET_MOVE_NATIVE, 0, all & ~keep, CORUN_F_OWN_BACK);
    shadow_corun_set_led_cede_mask(all);             /* every light is Move's */
    const st = shadow_corun_state();
    keepMask = st ? st.keep_mask : 0;
    showMove(false);
}

/* ---------- the screen ---------- */
/* 4 bytes in base64url, as docs/index.html reads them */
function short(ip) {
    const abc = 'ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_', n = ip.split('.').reduce((v, b) => v * 256 + Number(b), 0);
    return [26, 20, 14, 8, 2].map(s => abc[Math.floor(n / 2 ** s) % 64]).join('') + abc[n % 4 * 16];
}
/* The code is 58 pixels of 64, so its margin runs off the screen: only what is on it is drawn. */
const canvas = { fillRect(a, b, w, h, c) { const x0 = Math.max(0, a), y0 = Math.max(0, b); fill_rect(x0, y0, Math.min(128, a + w) - x0, Math.min(64, b + h) - y0, c); } };
const middle = (s, y) => print(Math.floor((128 - text_width(s)) / 2), y, s, 1);
function message(a, b) {
    clear_screen();
    print(0, 0, 'Magic Move', 1);
    print(0, 20, a, 1);
    if (b) print(0, 32, b, 1);
    print(0, 55, 'Back: leave', 1);
}
function drawCode() {
    clear_screen();
    drawQr(canvas, qrFor(PAGE + '#' + short(ip)), -1, -1, QR_SCALE);
    ['Scan with', 'your phone', '', 'It has to', 'be on the', 'same WiFi'].forEach((s, i) => { if (s) print(68, 6 + i * 9, s, 1); });
}
function drawHand() {
    clear_screen();
    print(0, 0, theremin ? 'Theremin' : 'Effects', 1);
    draw_rect(0, 11, 128, 42, 1);
    if (theremin) {
        const n = Math.round(pitch / 10), name = NAMES[n % 12];
        print(127 - text_width(name), 0, name, 1);
        fill_rect(2 + Math.round(Math.max(0, Math.min(1, (pitch / 10 - 57) / 24)) * 116), 44 - Math.round(y * .31), 8, 8, 1);
        print(0, 55, 'low', 1); middle('lean: louder', 55); print(127 - text_width('high'), 55, 'high', 1);
    } else {
        const size = 8 + Math.round(shake * .08);
        fill_rect(Math.max(1, Math.min(127 - size, 64 - (size >> 1) + Math.round(x * .55))), Math.max(12, 44 - (size - 8) - Math.round(y * .31)), size, size, 1);
        print(0, 55, 'muffled', 1); middle('echo', 13); print(127 - text_width('thin'), 55, 'thin', 1);
    }
}
function draw() {
    if (server === 3) message("Can't start");
    else if (server === 2) message('Port ' + PORT + ' is in use', 'Restart Move');
    else if (!ip) message('No network.', 'Join WiFi first');
    else if (!server) message('One moment...');
    else if (phone) drawHand();
    else drawCode();
}

/* ---------- Schwung's hooks ---------- */
globalThis.init = function () {
    told = {}; ready = false; ip = ''; server = phone = theremin = x = y = shake = pitch = 0;
    keepMask = 0; moveScreen = false; dirty = true; drawnAt = polledAt = lookedAt = 0; left = false;
    missing = typeof shadow_corun_begin_cede !== 'function' || typeof shadow_corun_set_led_cede_mask !== 'function' ? 'Update Schwung' : '';
    loadedBy = Date.now() + LOAD_MS;
    if (!missing) quietGestures();
};

globalThis.tick = function () {
    const t = Date.now();
    if (left) return;
    if (missing) { message(missing); return; }
    if (!ready) {                                    /* dsp.so is loaded in the background */
        if (!poll()) { message(t > loadedBy ? "dsp.so didn't load" : 'Loading', t > loadedBy ? 'Install again' : ''); return; }
        ready = true;
        share();
        announce('Magic Move. Scan the code with your phone');
    }
    if (t - lookedAt >= LOOK_MS) { lookedAt = t; look(); }
    if (t - polledAt >= POLL_MS) { polledAt = t; poll(); }
    if (dirty && !moveScreen && t - drawnAt >= DRAW_MS) { drawnAt = t; dirty = false; draw(); }
};

globalThis.onMidiMessageInternal = function (data) {
    if (!data || left || (data[0] & 0xF0) !== MidiCC) return;
    const cc = data[1], v = data[2];
    if (cc === MoveBack) {
        if (!v) return;
        left = true;
        announce('Magic Move off');
        host_exit_module();                          /* ends in Schwung's Tools menu... */
        if (typeof shadow_request_exit === 'function') shadow_request_exit();      /* ...so go on to Move */
    } else if (cc === MoveShift && ready) { trackIsMoves(!v); showMove(v > 0); }
};
globalThis.onMidiMessageExternal = function () {};
globalThis.onUnload = restoreGestures;
