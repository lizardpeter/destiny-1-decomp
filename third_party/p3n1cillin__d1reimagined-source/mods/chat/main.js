// SPDX-FileCopyrightText: Copyright 2026 Project Tiger contributors
// SPDX-License-Identifier: GPL-2.0-or-later
// Chat: a box on the right. The server decides everything (who may say what, names, titles);
// this draws what it sends and passes on what the player types, as plain text.
'use strict';

const TEXT = {
    fireteam: 'Fireteam',
    global: 'Global',
    to: 'To ',
    welcome: ': chat. Keep it friendly; /help for commands.',
    unavailable: "Chat isn't available on these servers.",
    notSent: "The message couldn't be sent.",
    muted: 'You have muted: ',
    mutedNobody: "You haven't muted anyone.",
    unread: ' new - ',
};
const COLOUR = { fireteam: 0x5cb3ffff, global: 0xffffffff, whisper: 0xff80d5ff, system: 0xffe066ff, refused: 0xff5c5cff };
const SIZE = { Small: 15, Medium: 18, Large: 22 };
const SHOWN = 6, KEPT = 200, FADE = 10, MAX = 200, COUNT_FROM = 160;
// longer than anything the server writes: a longer one is dropped, as is anything of another shape
const LONG = 800, NAME = 100;
const isText = (v, max = LONG) => typeof v === 'string' && v.length <= max;
const isObject = v => v !== null && typeof v === 'object' && !Array.isArray(v);
const isName = v => v === undefined || v === null || isText(v, NAME);
const isLine = v => isObject(v) && isText(v.text) && isName(v.from) && isName(v.title);

const box = mod.textbox({ max: MAX });
const lines = [], typed = [];
let open = false, connected = false, available = true, greeted = false;
let channel = 'global', chosen = false, target = '', channels = ['fireteam', 'global'], you = '', whisperer = '';
let scroll = 0, recall = -1, unread = 0, n = 0, sent = null, refusal = null;
let muted = null; // names, when the server sends them

const hidden = () => mod.game.where === 'title' || mod.game.where === 'loading';

// one space between words, so that no line can be laid out to look like several
const tidy = s => String(s).replace(/\s+/g, ' ').trim();

function add(line, at) {
    const text = tidy(line.text), said = isText(line.said) ? tidy(line.said) : text;
    // ids start again when the server does, so the time and the words count too
    if (line.id !== undefined && lines.some(l => l.id === line.id && l.t === line.t && l.text === text)) return;
    lines.push({ id: line.id, t: line.t, ch: Object.hasOwn(COLOUR, line.ch) ? line.ch : 'system', from: line.from && tidy(line.from),
                 title: line.title && tidy(line.title), text, said, at });
    if (lines.length > KEPT) lines.shift();
    if (scroll > 0) scroll = Math.min(scroll + 1, Math.max(0, lines.length - SHOWN));
}
const system = text => add({ ch: 'system', text }, mod.now());

function shown(line) {
    const who = line.from ? (line.title ? '[' + line.title + '] ' : '') + line.from + ': ' : '';
    return who + (mod.settings.language ? line.text : line.said);
}

function close() {
    if (!open) return;
    open = false;
    scroll = 0;
    recall = -1;
    mod.input.capture(false);
}

function openBox() {
    if (!mod.input.capture(true)) return false;
    open = true;
    unread = 0;
    return true;
}

function choose(ch, name) {
    channel = ch;
    target = name || '';
    chosen = true;
}

// "/g ", "/f ", "/w name " and "/r " switch the channel while typing
function prefixes() {
    const m = /^\/(?:(g|f) |w (\S+) |(r) )/i.exec(box.text);
    if (!m) return;
    if (m[3] && !whisperer) return;
    const rest = box.text.slice(m[0].length);
    if (m[1]) choose(m[1].toLowerCase() === 'g' ? 'global' : 'fireteam');
    else choose('whisper', m[2] || whisperer);
    box.set(rest);
}

function send() {
    const text = box.text.trim();
    if (!text) {
        box.clear();
        close();
        return;
    }
    typed.push(text);
    if (typed.length > 50) typed.shift();
    if (/^\/mute$/i.test(text) && muted) {
        system(muted.length ? TEXT.muted + muted.join(', ') : TEXT.mutedNobody);
        box.clear();
        close();
        return;
    }
    const say = /^\/(g|f)\s+(.+)$/i.exec(text);
    let msg;
    if (say) msg = { op: 'say', ch: say[1].toLowerCase() === 'g' ? 'global' : 'fireteam', text: say[2], n: ++n };
    else if (text.startsWith('/')) msg = { op: 'cmd', text };
    else if (channel === 'whisper') msg = { op: 'cmd', text: '/w ' + target + ' ' + text };
    else msg = { op: 'say', ch: channel, text, n: ++n };
    sent = { n: msg.n, draft: text, channel, target };
    refusal = null;
    if (mod.net.send(msg)) box.clear();
    else refusal = { text: TEXT.notSent, until: mod.now() + 8 };
    close();
}

function earlier(step) {
    if (!typed.length) return;
    if (recall < 0) recall = typed.length;
    recall = Math.max(0, Math.min(typed.length, recall + step));
    box.set(typed[recall] || '');
}

function scrollBy(rows) {
    scroll = Math.max(0, Math.min(Math.max(0, lines.length - SHOWN), scroll + rows));
}

mod.on('key', ev => {
    if (!open) {
        const wanted = ev.key === mod.settings.open || (mod.settings.open === 'enter' && ev.key === 'numpad_enter');
        if (!ev.down || ev.repeat || !wanted || ev.alt || ev.ctrl) return false;
        return connected && available && !hidden() && openBox();
    }
    if (!ev.down) return false;
    switch (ev.key) {
    case 'escape': close(); break;
    case 'enter':
    case 'numpad_enter': if (!ev.repeat) send(); break;
    case 'tab': {
        const i = channels.indexOf(channel);
        choose(channels[(i + 1) % channels.length]);
        break;
    }
    case 'up': earlier(-1); break;
    case 'down': earlier(1); break;
    case 'page_up': scrollBy(SHOWN - 1); break;
    case 'page_down': scrollBy(1 - SHOWN); break;
    default: box.key(ev);
    }
    return true;
});

mod.on('text', s => {
    if (!open) return false;
    box.insert(s);
    prefixes();
    return true;
});

mod.on('wheel', dy => {
    if (!open) return false;
    scrollBy(dy > 0 ? 1 : -1);
    return true;
});

mod.on('connected', () => {
    connected = true;
    available = true;
    mod.net.send({ op: 'hello', v: 1 });
});

mod.on('disconnected', () => {
    mod.net.send({ op: 'bye' });
    connected = false;
    close();
});

mod.on('game', () => { if (hidden()) close(); });

mod.on('net', m => {
    if (!isObject(m)) return;
    switch (m.op) {
    case 'state':
        you = isObject(m.you) && isText(m.you.name, NAME) ? m.you.name : '';
        if (Array.isArray(m.muted)) muted = m.muted.filter(v => isText(v, NAME)).slice(0, KEPT);
        if (Array.isArray(m.channels)) {
            const known = m.channels.filter(c => c === 'fireteam' || c === 'global');
            if (known.length) channels = known;
        }
        if (!chosen) channel = m.fireteam >= 2 && channels.includes('fireteam') ? 'fireteam' : channels[channels.length - 1];
        if (!greeted) {
            greeted = true;
            system(mod.keyName('open') + TEXT.welcome);
        }
        break;
    case 'history':
        // old lines: there to scroll back to, not to pop up
        if (Array.isArray(m.lines)) for (const line of m.lines.slice(-KEPT)) if (isLine(line)) add(line, -FADE);
        break;
    case 'line':
        if (!isLine(m)) break;
        add(m, mod.now());
        if (m.ch === 'whisper' && m.from && m.from !== you) whisperer = m.from;
        if (hidden()) unread++;
        break;
    case 'note':
        if (!isText(m.text)) break;
        if (m.kind !== 'refused') {
            system(m.text);
            break;
        }
        refusal = { text: m.text, until: mod.now() + 8 };
        // give the refused text back, unless something new is being typed
        if (sent && (m.n === undefined || m.n === sent.n) && !box.length) {
            box.set(sent.draft);
            channel = sent.channel;
            target = sent.target;
        }
        break;
    case 'join':
        if (isText(m.session) && isText(m.invitation)) mod.join(m.session, m.invitation);
        break;
    case 'unavailable':
        if (available) system(TEXT.unavailable);
        available = false;
        close();
        break;
    }
});

// rows of text no wider than width; long words are broken. Rows after the first are drawn
// indented, so room is left for that
function wrap(text, size, width) {
    const rows = [];
    let row = '';
    width -= size;
    for (let word of tidy(text).split(' ')) {
        const joined = row ? row + ' ' + word : word;
        if (mod.draw.width(size, joined) <= width) {
            row = joined;
            continue;
        }
        if (row) rows.push(row);
        let chars = Array.from(word);
        while (chars.length > 1 && mod.draw.width(size, chars.join('')) > width) {
            let lo = 1, hi = chars.length - 1;
            while (lo < hi) {
                const mid = (lo + hi + 1) >> 1;
                if (mod.draw.width(size, chars.slice(0, mid).join('')) <= width) lo = mid;
                else hi = mid - 1;
            }
            rows.push(chars.slice(0, lo).join(''));
            chars = chars.slice(lo);
        }
        row = chars.join('');
    }
    if (row) rows.push(row);
    return rows;
}

const faded = (colour, alpha) => colour - 0xff + Math.round(255 * alpha);

function write(x, y, size, colour, text, alpha) {
    mod.draw.text(x + 1, y + 1, size, faded(0x000000ff, alpha * 0.8), text);
    mod.draw.text(x, y, size, faded(colour, alpha), text);
}

mod.on('draw', () => {
    if (hidden()) return;
    const { w, h, scale } = mod.draw.size();
    const size = (SIZE[mod.settings.size] || SIZE.Medium) * scale;
    const row = size * 1.3, pad = size * 0.4;
    const width = Math.min(w * 0.34, size * 30);
    const x = w * 0.975 - width; // on the right, clear of the health, weapons and destinations on the left
    const now = mod.now();
    let y = h * 0.73; // the bottom of the box, above the game's "Waiting for Fireteam Leader"

    const end = lines.length - (open ? scroll : 0);
    const visible = [];
    for (let i = end - 1; i >= 0 && visible.length < SHOWN; i--) {
        const line = lines[i];
        const alpha = open || !mod.settings.fade ? 1 : Math.min(1, FADE - (now - line.at));
        if (alpha <= 0) break;
        visible.push([line, alpha]);
    }

    if (open) {
        mod.draw.rect(x - pad, y - row - pad, width + 2 * pad, row + 2 * pad, 0x000000b0, pad);
        const label = (channel === 'whisper' ? TEXT.to + target : TEXT[channel]) + ': ';
        const colour = COLOUR[channel];
        const start = mod.draw.width(size, label);
        const caret = start + mod.draw.width(size, box.before);
        const shift = Math.max(0, caret - width + size);
        const left = x - shift, top = y - row + (row - size) / 2;
        mod.draw.clip(x, y - row, width, row);
        const [a, b] = box.selection;
        if (b > a) {
            const chars = Array.from(box.text);
            const from = mod.draw.width(size, chars.slice(0, a).join(''));
            const to = mod.draw.width(size, chars.slice(0, b).join(''));
            mod.draw.rect(left + start + from, top, to - from, size * 1.1, 0x3060c0c0);
        }
        mod.draw.text(left, top, size, colour, label);
        mod.draw.text(left + start, top, size, colour, box.text);
        if (now % 1 < 0.6) mod.draw.rect(left + caret, top, Math.max(1, scale * 2), size * 1.1, colour);
        mod.draw.clip();
        if (box.length >= COUNT_FROM)
            write(x - 2 * pad - mod.draw.width(size * 0.8, MAX + '/' + MAX), top, size * 0.8,
                  box.length >= MAX ? COLOUR.refused : COLOUR.system, box.length + '/' + MAX, 1);
        y -= row + 2 * pad;
    }

    if (refusal && now < refusal.until) {
        const rows = wrap(refusal.text, size, width);
        y -= rows.length * row;
        rows.forEach((text, i) => write(x + (i ? size : 0), y + i * row, size, COLOUR.refused, text, 1));
    }

    if (open && visible.length) {
        const rows = visible.reduce((sum, [line]) => sum + measured(line, size, width).length, 0);
        mod.draw.rect(x - pad, y - rows * row - pad, width + 2 * pad, rows * row + pad, 0x00000070, pad);
    }
    for (const [line, alpha] of visible) {
        const rows = measured(line, size, width);
        y -= rows.length * row;
        rows.forEach((text, i) => write(x + (i ? size : 0), y + i * row, size, COLOUR[line.ch], text, alpha));
    }

    if (!open && unread) write(x, y - row, size * 0.9, COLOUR.system, unread + TEXT.unread + mod.keyName('open'), 1);
});

// wrapping is remembered per line: measuring text every frame would cost the game time
function measured(line, size, width) {
    const key = size + ' ' + width + ' ' + mod.settings.language;
    if (line.key !== key) {
        line.key = key;
        line.rows = wrap(shown(line), size, width);
    }
    return line.rows;
}
