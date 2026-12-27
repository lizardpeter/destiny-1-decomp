// SPDX-License-Identifier: GPL-2.0-or-later
// The item maker's page. Everything it shows comes from item_maker.py; every pick is checked there again.
'use strict';
const $ = id => document.getElementById(id);
const GUNS = [6, 7, 8], SPARROW = 10, SHADER = 13, NONE = 0xFFFF, SHOWN = 150;
const BLANK = 'data:image/gif;base64,R0lGODlhAQABAAAAACH5BAEKAAEALAAAAAABAAEAAAICTAEAOw==';
let gear = new Map(), perks = new Map(), stats = {}, most = {}, state = {}, bench = null, busy = false, said = 0;

const isGun = g => GUNS.includes(g.slot);
const kind = g => isGun(g) ? 'gun' : g.slot === SPARROW ? 'sparrow' : g.slot === SHADER ? 'shader' : 'armour';

function make(tag, props = {}, ...kids) {
  const e = Object.assign(document.createElement(tag), props);
  e.append(...kids);
  return e;
}

function picture(name) {
  if (!name) return make('span', { className: 'blank' });
  const i = make('img', { alt: '', loading: 'lazy', src: '/icon/' + encodeURIComponent(name) });
  i.onerror = () => i.replaceWith(make('span', { className: 'blank' }));
  return i;
}

function line(icon, title, under, onclick) {
  const b = make('button', { className: 'line', onclick }, picture(icon), make('span', {}, make('b', { textContent: title }), make('small', { textContent: under })));
  return b;
}

function say(text, bad = false) {
  said = Date.now();
  $('note').textContent = text;
  $('note').className = bad ? 'bad' : '';
}

async function ask(path, body) {
  const r = await fetch(path, body && { method: 'POST', headers: { 'Content-Type': 'application/json' }, body: JSON.stringify(body) });
  const out = await r.json();
  if (out.error) throw new Error(out.error);
  return out;
}

async function doing(what) {
  if (busy) return;
  busy = true;
  document.querySelectorAll('#bench .end button').forEach(b => { b.disabled = true; });
  try { await what(); } catch (e) { say(e.message, true); }
  busy = false;
  draw();
}

// ── the switch ──
function drawSwitch() {
  const b = $('switch'), known = typeof state.on === 'boolean';
  b.disabled = !known;
  b.setAttribute('aria-pressed', String(state.on === true));
  b.textContent = 'Your items in the game: ' + (state.on ? 'On' : 'Off');
  $('off-hint').hidden = state.on !== false;
}

$('switch').onclick = async () => {
  if (busy) return;
  busy = true;
  try {
    const out = await ask('/api/switch', { on: !state.on });
    state.on = out.on;
    drawSwitch();
    say(out.message);
  } catch (e) { say(e.message, true); }
  busy = false;
};

// ── another vehicle in place of the sparrow: only what the game has loaded where you are ──
async function drawVehicles() {
  const v = await ask('/api/vehicles'), s = $('vehicle');
  if (document.activeElement === s && s.dataset.busy) return;
  const list = [{ id: '', name: 'Your own sparrow' }, ...v.here];
  if (v.chosen !== null && !v.here.some(x => x.id === v.chosen)) list.push({ id: v.chosen, name: 'Your pick (not loaded here)' });
  s.replaceChildren(...list.map(x => make('option', { value: String(x.id), textContent: x.name })));
  s.value = v.chosen === null ? '' : String(v.chosen);
  s.disabled = list.length < 2;
  $('vehicle-note').textContent = !state.on ? 'Switch your items on first.' : v.note || (v.chosen === null ? 'These are loaded where you are. Pick one, then call your sparrow.' : v.in ? 'Call your sparrow to get it.' : '');
}
$('vehicle').onfocus = () => { $('vehicle').dataset.busy = '1'; };
$('vehicle').onblur = () => { delete $('vehicle').dataset.busy; };
$('vehicle').onchange = async () => {
  try { say((await ask('/api/vehicle', { id: $('vehicle').value === '' ? null : Number($('vehicle').value) })).message); } catch (e) { say(e.message, true); }
  $('vehicle').blur();
  drawVehicles().catch(() => {});
};

// ── what the Guardian has ──
async function refresh() {
  try {
    state = await ask('/api/state');
  } catch (e) {
    if (gear.size) say(e.message, true); else $('note').textContent = e.message;
    return;
  }
  drawSwitch();
  if (!state.ready) { $('note').textContent = state.note; return; }
  if (!gear.size) {
    const parts = await ask('/api/parts');
    gear = new Map(parts.gear.map(g => [g.content, g]));
    perks = new Map(parts.perks.map(p => [p.id, p]));
    ({ stats, most } = parts);
  }
  if (Date.now() - said > 9000) {
    if (state.server === false) say('Your server is too old for made items: you can save them, but the game will show the originals.', true);
    else say(state.running ? (state.on ? 'The game is on. Changes to what you wear show at once.' : 'The game is on.') : 'The game is off. You can change what you have; new items need the game.');
  }
  drawHeld();
  drawVehicles().catch(() => {});
}

function drawHeld() {
  const list = [...state.held].sort((a, b) => gear.get(a.content).slot - gear.get(b.content).slot || b.equipped - a.equipped);
  const old = $('held').scrollTop;
  $('held').replaceChildren(...list.map(h => {
    const g = gear.get(h.content);
    const b = line(g.icon, h.made ? h.made.name : g.name, [g.type, h.equipped && 'worn', h.made && 'made by you'].filter(Boolean).join(', '), () => open(h.content, h.instance, h.made));
    b.classList.toggle('on', bench !== null && bench.instance === h.instance);
    return make('li', {}, b);
  }));
  if (!list.length) $('held').append(make('li', { className: 'hint', textContent: 'No Guardian read yet. Sign in to the game once.' }));
  $('held').scrollTop = old;
}

// ── the item being made ──
function open(base, instance, made) {
  bench = { instance, pick: Object.assign({ base, look: null, colours: null, swap: false, parts: {}, perks: [], stats: {}, name: gear.get(base).name }, structuredClone(made || {}), { base }) };
  draw();
}

function draw() {
  $('bench').hidden = !bench;
  $('empty').hidden = !!bench;
  drawHeld();
  if (!bench) return;
  const p = bench.pick, base = gear.get(p.base), look = gear.get(p.look) || base, colours = gear.get(p.colours) || look;
  $('base-icon').src = base.icon ? '/icon/' + encodeURIComponent(base.icon) : BLANK;
  if (document.activeElement !== $('name')) $('name').value = p.name;
  $('what').textContent = `${base.rarity} ${base.type}. In the game it is still called ${base.name}.`;
  for (const [id, g] of [['pick-look', look], ['pick-colours', colours]]) {
    $(id).querySelector('b').textContent = g === base ? 'Its own' : g.name;
    $(id).querySelector('img').src = g.icon ? '/icon/' + encodeURIComponent(g.icon) : BLANK;
  }
  const shader = kind(base) === 'shader';
  $('pick-look').parentElement.hidden = $('perk-box').hidden = shader;
  $('parts').hidden = !shader;
  $('parts').replaceChildren(...(shader ? base.dyes.map(([ch]) => ch).sort((a, b) => a - b) : []).map((ch, i) => {
    const part = p.parts[ch], from = part && gear.get(part[0]);
    const img = make('img', { alt: '', src: (from || base).icon ? '/icon/' + encodeURIComponent((from || base).icon) : BLANK });
    img.onerror = () => { img.src = BLANK; };
    return make('button', { className: 'card', onclick: () => pickPart(base, ch, i) }, make('small', { textContent: `Color ${i + 1}` }), img,
      make('b', { textContent: from ? partName(from, part[1]) : 'Its own' }));
  }));
  $('swap-line').hidden = !isGun(base) || (p.look === null && p.colours === null);
  $('swap').checked = p.swap;
  $('perks').replaceChildren(...p.perks.map((id, i) => {
    const k = perks.get(id);
    const b = make('button', { textContent: 'Remove', onclick: () => { p.perks.splice(i, 1); draw(); } });
    return make('li', { className: 'line' + (k && k.exotic ? ' exotic' : '') }, picture(k && k.icon),
      make('span', {}, make('b', { textContent: k ? k.name : 'Not in your game' }), make('small', { textContent: k ? k.about : '' })), b);
  }));
  const own = base.stats.filter(([k]) => k in most && stats[k]);
  $('stat-box').hidden = !own.length;
  $('stats').replaceChildren(...own.map(([k, v]) => {
    const now = p.stats[k] ?? v;
    const row = make('label', { className: 'stat' }, make('span', { textContent: stats[k] }));
    const slide = make('input', { type: 'range', min: 0, max: most[k], value: now }), box = make('input', { type: 'number', min: 0, max: most[k], value: now });
    const set = (from, to) => {
      const n = Math.max(0, Math.min(most[k], Math.round(Number(from.value) || 0)));
      to.value = n;
      if (n === v) delete p.stats[k]; else p.stats[k] = n;
      row.classList.toggle('changed', n !== v);
    };
    slide.oninput = () => set(slide, box);
    box.oninput = () => set(box, slide);
    row.classList.toggle('changed', now !== v);
    row.append(slide, box);
    return row;
  }));
  $('save').textContent = bench.instance ? 'Save' : 'Make it';
  $('save').disabled = busy || (!bench.instance && !state.running);
  $('share').disabled = $('reset').disabled = busy || !state.held.some(h => h.instance === bench.instance && h.made);
}

// ── picking from a long list ──
function choose({ hint, all, filters, row, take, search }) {
  $('picker-hint').textContent = hint;
  $('search').value = '';
  $('filter').replaceChildren(...Object.keys(filters).map(f => make('option', { textContent: f })));
  $('filter').hidden = Object.keys(filters).length < 2;
  const show = () => {
    const words = $('search').value.toLowerCase().split(/\s+/).filter(Boolean), keep = filters[$('filter').value];
    const found = all.filter(x => keep(x) && words.every(w => search(x).includes(w)));
    $('choices').replaceChildren(...found.slice(0, SHOWN).map(x => {
      const b = row(x);
      b.onclick = () => { $('picker').close(); take(x); };
      return make('li', {}, b);
    }));
    if (found.length > SHOWN) $('choices').append(make('li', { className: 'hint', textContent: `${found.length - SHOWN} more. Search to find them.` }));
    if (!found.length) $('choices').append(make('li', { className: 'hint', textContent: 'Nothing found.' }));
  };
  $('search').oninput = $('filter').onchange = show;
  show();
  $('picker').showModal();
}

const byName = (a, b) => (b.rarity === 'Exotic') - (a.rarity === 'Exotic') || a.name.localeCompare(b.name);
const gearRow = g => {
  const b = line(g.icon, g.name, [g.rarity, g.type].filter(Boolean).join(' '));
  b.classList.toggle('exotic', g.rarity === 'Exotic');
  return b;
};
const gearWords = g => `${g.name} ${g.type} ${g.rarity}`.toLowerCase();
const mine = g => g.cls === 'Any' || g.cls === ['Titan', 'Hunter', 'Warlock'][state.cls];
const kinds = list => Object.fromEntries([['All', () => true], ...[...new Set(list.map(g => g.type))].filter(Boolean).sort().map(t => [t, g => g.type === t])]);

// ── a shader's colors, one by one ──
const channels = g => g.dyes.map(d => d[0]).sort((a, b) => a - b);
const partName = (g, ch) => `${g.name}, color ${channels(g).indexOf(ch) + 1}`;
function pickPart(base, ch, at) {
  const p = bench.pick;
  const all = [...gear.values()].filter(g => ['shader', 'armour'].includes(kind(g)) && g.dyes.length).sort((a, b) => a.name.localeCompare(b.name))
    .flatMap(g => channels(g).map(c => ({ g, c })));
  all.unshift({ g: base, c: ch, own: true });
  choose({ hint: `Color ${at + 1} of this shader is taken from the one you pick. The pictures are of the whole shader or armor piece.`, all,
    filters: { Shaders: x => x.own || kind(x.g) === 'shader', 'Colors of armor': x => x.own || kind(x.g) === 'armour' },
    row: x => line(x.g.icon, x.own ? 'Its own' : partName(x.g, x.c), [x.g.rarity, x.g.type].filter(Boolean).join(' ')),
    search: x => `${gearWords(x.g)} color ${channels(x.g).indexOf(x.c) + 1}`,
    take: x => { if (x.own) delete p.parts[ch]; else p.parts[ch] = [x.g.content, x.c]; draw(); } });
}

const START = {
  gun: 'What it starts as. This decides how it shoots, reloads and is held.',
  armour: 'What it starts as. You can change its look afterwards.',
  sparrow: 'What it starts as. You can change what it rides like afterwards.',
  shader: 'What it starts as. You can change each of its colors afterwards.' };

function pickNew(what) {
  const all = [...gear.values()].filter(g => kind(g) === what && g.givable && mine(g)).sort(byName);
  choose({ hint: START[what], all, filters: kinds(all), row: gearRow, search: gearWords, take: g => open(g.content, null, null) });
}

for (const what of ['gun', 'armour', 'sparrow', 'shader']) $('new-' + what).onclick = () => gear.size && pickNew(what);
$('pick-look').onclick = () => {
  const p = bench.pick, base = gear.get(p.base);
  const fits = kind(base) === 'sparrow' ? g => g.slot === SPARROW && g.object !== NONE : g => g.slot === base.slot && (!isGun(base) || g.type === base.type) && g.models[state.cls] !== NONE;
  const all = [base, ...[...gear.values()].filter(g => g !== base && fits(g)).sort(byName)];
  choose({ hint: kind(base) === 'sparrow' ? 'Your sparrow becomes this one: its body and the way it drives.' : isGun(base) ? 'Guns of the same type, so your hands still fit.' : 'Armor for the same place that fits your class.', all, filters: { All: () => true }, row: gearRow, search: gearWords,
    take: g => { p.look = g === base ? null : g.content; draw(); } });
};
$('pick-colours').onclick = () => {
  const p = bench.pick, base = gear.get(p.base);
  const all = [...gear.values()].filter(g => g.dyes.length && (g.slot === SHADER || kind(g) === kind(base))).sort((a, b) => a.name.localeCompare(b.name));
  const filters = kind(base) === 'sparrow' ? { 'Colors of sparrows': g => g.slot === SPARROW, 'Shaders (an experiment on sparrows)': g => g.slot === SHADER } : isGun(base) ? { 'Colors of guns': isGun, 'Shaders (an experiment on guns)': g => g.slot === SHADER } : { Shaders: g => g.slot === SHADER, 'Colors of armor': g => g.slot !== SHADER };
  choose({ hint: 'Takes the colors of this one. Without a pick, the colors go with the look.', all, filters, row: gearRow, search: gearWords, take: g => { p.colours = g.content; draw(); } });
};
$('add-perk').onclick = () => {
  const p = bench.pick, gun = isGun(gear.get(p.base));
  const all = [...perks.values()].filter(k => gun || k.where === 'worn');
  const filters = { 'Exotic perks': k => k.exotic, ...(gun ? { 'Perks of guns': k => k.where === 'gun' } : {}), 'Perks of armor, sparrows and classes': k => k.where === 'worn', All: () => true };
  choose({ hint: gun ? 'Gun perks count while you hold it, armor perks while it is in its slot.' : 'These count while you wear it.', all, filters,
    row: k => {
      const from = [k.items.slice(0, 3).join(', '), k.classes.length === 1 && k.classes[0]].filter(Boolean).join(' · ');
      const b = line(k.icon, k.name, `${k.about} (${from})`);
      b.classList.toggle('exotic', k.exotic);
      return b;
    },
    search: k => `${k.name} ${k.about} ${k.items.join(' ')} ${k.types.join(' ')} ${k.classes.join(' ')}`.toLowerCase(), take: k => { p.perks.push(k.id); draw(); } });
};
for (const i of document.querySelectorAll('#bench img')) i.onerror = () => { i.src = BLANK; };
$('close').onclick = () => $('picker').close();
$('name').oninput = () => { bench.pick.name = $('name').value; };
$('swap').onchange = () => { bench.pick.swap = $('swap').checked; };
$('save').onclick = () => doing(async () => {
  say(bench.instance ? 'Saving' : 'Making it');
  const out = await ask(bench.instance ? '/api/save' : '/api/make', { instance: bench.instance, pick: bench.pick });
  bench.instance = out.instance;
  say(out.message);
  state = await ask('/api/state');
});
$('reset').onclick = () => doing(async () => {
  const out = await ask('/api/reset', { instance: bench.instance });
  state = await ask('/api/state');
  open(bench.pick.base, bench.instance, null);
  say(out.message);
});

// ── sharing ──
function textBox(hint, text, ok) {
  $('text-hint').textContent = hint;
  $('text').value = text;
  $('text').readOnly = !ok;
  $('text-ok').hidden = !ok;
  $('text-ok').onclick = ok;
  $('text-box').showModal();
  if (!ok) $('text').select();
}
$('text-close').onclick = () => $('text-box').close();
$('share').onclick = () => doing(async () => {
  textBox('Copy this and send it. Whoever gets it presses "Open shared". It holds no game files and nothing about you.', JSON.stringify(await ask('/api/share?instance=' + bench.instance), null, 1), null);
});
$('open-shared').onclick = () => gear.size && textBox('Paste the shared item here.', '', () => doing(async () => {
  const { pick } = await ask('/api/unshare', { text: $('text').value });
  $('text-box').close();
  open(pick.base, null, pick);
}));

refresh();
setInterval(() => { if (!busy) refresh(); }, 4000);
