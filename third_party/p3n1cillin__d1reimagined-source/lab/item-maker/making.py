# SPDX-License-Identifier: GPL-2.0-or-later
"""From what the player picked to what the server reads (`D1_CUSTOM_ITEMS`, custom_items.rs), and back.

A made item is a real item of the Guardian; the file says by its instance id what is different about it. What was picked is
kept beside the numbers under "maker", which the server passes over, so the page can open the item again and share it.
"""
import json
import os

from catalogue import ARMOUR_SLOTS, CLASSES, NO_MODEL, NO_OBJECT, SHADER_SLOT, SHADER_TO_GUN, SHADER_TO_SPARROW, SPARROW_SLOT, WEAPON_SLOTS

FILE = 'custom-items.json'
GUN_PERKS, WORN_PERKS, OPTIONS = 16, 32, 16  # the places the server's file format has (custom_items.rs)
SHARE = 'tiger-item'


class Wrong(Exception):
    """Something was picked that can't be. The text goes to the page."""


def kind(g):
    """Colours go from one item to another only within a kind; a shader's go to all of them."""
    return 'gun' if g['slot'] in WEAPON_SLOTS else 'sparrow' if g['slot'] == SPARROW_SLOT else 'shader' if g['slot'] == SHADER_SLOT else 'armour'


def looks(gear, base, cls):
    """The items whose model `base` can wear: guns of the same type, armour of the same place that fits the class, any sparrow."""
    b = gear[base]
    for g in gear.values():
        if b['slot'] == SPARROW_SLOT:
            if g['slot'] == SPARROW_SLOT and g['object'] != NO_OBJECT:
                yield g
            continue
        if g['slot'] == b['slot'] and (g['slot'] in ARMOUR_SLOTS or g['type'] == b['type']) and g['models'][cls] != NO_MODEL:
            yield g


def colours_from(gear, base, giver):
    """The colours of item `giver` (a gun, an armour piece, a sparrow or a shader) on the channels of `base`."""
    b, g = gear[base], gear[giver]
    if g['slot'] == SHADER_SLOT:
        locked = {ch for ch, _ in b['locked']}
        goes = {'gun': SHADER_TO_GUN, 'sparrow': SHADER_TO_SPARROW}.get(kind(b))
        dyes = {(goes.get(ch) if goes else ch): dye for ch, dye in g['dyes']}
        return [(ch, dyes[ch]) for ch, _ in b['dyes'] if ch in dyes and ch not in locked]
    return list(g['dyes'])


def shader_dyes(gear, base, parts):
    """The colours of a made shader: `parts` says for some of its channels whose colour stands there, {channel: [item, its channel]}."""
    own, out = dict(gear[base]['dyes']), []
    for ch, (giver, theirs) in sorted((int(k), v) for k, v in parts.items()):
        g = gear.get(giver)
        if ch not in own or not g or kind(g) not in ('shader', 'armour') or theirs not in dict(g['dyes']):
            raise Wrong('that color does not fit this shader')
        if dict(g['dyes'])[theirs] != own[ch]:
            out.append((ch, dict(g['dyes'])[theirs]))
    return out


def with_maker(out, pick, b):
    kept = {k: pick[k] for k in ('base', 'look', 'colours', 'swap', 'parts', 'perks', 'stats', 'name') if pick.get(k) not in (None, '', [], {}, False)}
    kept['name'] = str(kept.get('name') or b['name'])[:60]
    out['maker'] = kept
    return out


def compile_item(gear, perks, most, pick, cls):
    """The server's entry for a pick {base, look, colours, swap, perks: [id], stats: {number: value}, name}; for a shader {base, parts, name}."""
    base = pick.get('base')
    if base not in gear:
        raise Wrong('this item cannot be changed here')
    b, out = gear[base], {}
    if kind(b) == 'shader':
        if any(pick.get(k) for k in ('look', 'colours', 'perks', 'stats')):
            raise Wrong('a shader has colors and nothing else')
        dyes = shader_dyes(gear, base, pick.get('parts') or {})
        return with_maker({'dyes': [list(d) for d in dyes]} if dyes else {}, pick, b)
    if pick.get('parts'):
        raise Wrong('only a shader is put together from colors')
    look = pick.get('look')
    if look is not None and look != base:
        if look not in {g['content'] for g in looks(gear, base, cls)}:
            raise Wrong('that look does not fit this item')
        if kind(b) == 'sparrow':
            out['object'] = gear[look]['object']
        else:
            out['model'] = gear[look]['models'][cls]
    # With another model go its own colours, unless others were picked.
    giver = pick.get('colours') if pick.get('colours') is not None else (look if out else None)
    dyes = []
    if giver is not None:
        if giver not in gear or kind(gear[giver]) not in ('shader', kind(b)):
            raise Wrong('those colours do not fit this item')
        dyes = colours_from(gear, base, giver)
    if pick.get('swap') and dyes:  # the same colours, on each other's parts
        dyes = [(ch, dye) for (ch, _), (_, dye) in zip(dyes, dyes[1:] + dyes[:1])]
    if dyes:
        out['dyes'] = [list(d) for d in dyes]
    gun, worn, options = [], [], []
    for key in pick.get('perks') or []:
        p = perks.get(key)
        if p is None:
            raise Wrong('one of the perks is not in your game')
        if p['where'] == 'gun' and b['slot'] not in WEAPON_SLOTS:
            raise Wrong(f"{p['name']} works on the gun that has it, so it can't go on {'a sparrow' if kind(b) == 'sparrow' else 'armour'}")
        (gun if p['where'] == 'gun' else worn).extend(p['perks'])
        options += [list(o) for o in p['options']]
    for what, have, room in (('gun perks', gun, GUN_PERKS), ('worn perks', worn, WORN_PERKS), ('ability changes', options, OPTIONS)):
        if len(have) > room:
            raise Wrong(f'too many {what}: {len(have)} of at most {room}')
    out.update({k: v for k, v in (('perks', gun), ('character_perks', worn), ('options', options)) if v})
    stats = {}
    for number, value in (pick.get('stats') or {}).items():
        number = int(number)
        if b['slot'] not in WEAPON_SLOTS or number not in dict(b['stats']) or number not in most:
            raise Wrong('this item does not have that stat')
        if type(value) is not int or not 0 <= value <= most[number]:
            raise Wrong(f'that stat goes from 0 to {most[number]}')
        if value != dict(b['stats'])[number]:
            stats[str(number)] = value
    if stats:
        out['stats'] = stats
    return with_maker(out, pick, b)


def path(store_dir):
    return os.path.join(store_dir, FILE)


def _read(store_dir):
    """(the switch, the items). A file that is not there is off and empty."""
    try:
        with open(path(store_dir), encoding='utf-8') as f:
            got = json.load(f)
        items = got['items']
        return got.get('on') is True, items
    except FileNotFoundError:
        return False, {}
    except (ValueError, KeyError, TypeError):
        raise Wrong(f'{FILE} in the player store does not read; nothing was changed')


def _write(store_dir, on, items):
    """The server never sees half a file."""
    target = path(store_dir)
    with open(target + '.tmp', 'w', encoding='utf-8') as f:
        json.dump({'on': on, 'items': items}, f, indent=1)
    os.replace(target + '.tmp', target)


def load(store_dir):
    return _read(store_dir)[1]


def is_on(store_dir):
    """Whether the player switched made items on; the server applies none otherwise."""
    return _read(store_dir)[0]


def switch(store_dir, on):
    _write(store_dir, on, load(store_dir))


def put(store_dir, instance, item):
    """Write or (item None) take out one item."""
    on, items = _read(store_dir)
    items.pop(instance, None)
    if item is not None:
        items[instance] = item
    _write(store_dir, on, items)


def share(gear, perks, item):
    """A made item as text for somebody else: hashes and perk ids, which mean the same on every PC with this build."""
    m = item['maker']
    out = {SHARE: 1, 'name': m['name'], 'base': gear[m['base']]['hash']}
    out.update({k: gear[m[k]]['hash'] for k in ('look', 'colours') if k in m})
    out.update({k: m[k] for k in ('swap', 'stats') if k in m})
    if m.get('parts'):
        out['parts'] = {ch: [gear[giver]['hash'], theirs] for ch, (giver, theirs) in m['parts'].items()}
    if m.get('perks'):
        out['perks'] = [{'id': k, 'name': perks[k]['name']} for k in m['perks'] if k in perks]
    return out


def unshare(gear, text):
    """The pick a shared text describes; what is in it is checked when the item is made."""
    try:
        got = json.loads(text)
        by_hash = {g['hash']: g['content'] for g in gear.values()}
        if got.get(SHARE) != 1:
            raise KeyError(SHARE)
        pick = {'name': str(got.get('name', ''))[:60], 'base': by_hash[got['base']], 'perks': [str(p['id']) for p in got.get('perks', [])],
                'stats': {str(int(k)): int(v) for k, v in (got.get('stats') or {}).items()}, 'swap': bool(got.get('swap'))}
        pick.update({k: by_hash[got[k]] for k in ('look', 'colours') if k in got})
        if got.get('parts'):
            pick['parts'] = {str(int(ch)): [by_hash[giver], int(theirs)] for ch, (giver, theirs) in got['parts'].items()}
        return pick
    except (ValueError, KeyError, TypeError, AttributeError):
        raise Wrong('that is not a shared item, or your game does not have what it is made of')


def class_number(name):
    return CLASSES.index(name) if name in CLASSES else 0
