# SPDX-License-Identifier: GPL-2.0-or-later
"""What an item can be made of: the game's own guns, armour, sparrows and shaders with their models and colours, and every perk of the game.

The perks come out of the player's own copy of the game: each named step of each talent grid, with the perk numbers and
ability options that stand in it (read by tools/item_manager/rebuild_perks.py, the reader the servers' own code is checked
against). Names and pictures are the public item data, which the item manager downloads. Nothing is written into the
repository; the finished list is kept in the item manager's data folder.
"""
import functools
import gzip
import hashlib
import json
import os
import struct
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
WEAPON_SLOTS = {6: 'Primary', 7: 'Special', 8: 'Heavy'}
ARMOUR_SLOTS = {1: 'Helmet', 2: 'Arms', 3: 'Chest', 4: 'Legs', 5: 'Class item'}
SPARROW_SLOT = 10
SHADER_SLOT = 13
MADE_SLOTS = {*WEAPON_SLOTS, *ARMOUR_SLOTS, SPARROW_SLOT, SHADER_SLOT}
# Worn things whose perks count for the Guardian: with subclass, sparrow, Ghost, artifact.
OWN_PERKS = {0, SPARROW_SLOT, 11, 16} | set(ARMOUR_SLOTS)
CLASSES = ('Titan', 'Hunter', 'Warlock')
NO_MODEL = NO_OBJECT = 0xFFFF
# A shader names colours for the channels of armour; a gun has two channels of its own. Ours: its first two go there.
SHADER_TO_GUN = {0: 5, 1: 6}
SHADER_TO_SPARROW = {0: 14}  # and a sparrow has one
# The two stats that follow from the item's level.
LEVEL_STATS = {0, 11}
KEPT = 3  # raise it when the shape of the kept list changes


def app_root():
    """The project the maker works with: D1_ITEM_MAKER_APP, else mod.json's "app", else the repository it lies in."""
    named = os.environ.get('D1_ITEM_MAKER_APP')
    if not named:
        with open(os.path.join(HERE, 'mod.json'), encoding='utf-8') as f:
            named = json.load(f).get('app')
    return os.path.abspath(os.path.join(HERE, named or os.path.join('..', '..')))


def item_manager():
    """The project's item manager as a module: the one place that reads and changes the Guardian."""
    folder = os.path.join(app_root(), 'tools', 'item_manager')
    if not os.path.isfile(os.path.join(folder, 'item_manager.py')):
        sys.exit(f'Item maker: no Project Tiger in {app_root()}. Put its folder into mod.json as "app".')
    if folder not in sys.path:
        sys.path.insert(0, folder)
    import item_manager as im
    return im


def rows(folder, name):
    """The rows of a fixture table, each a list of its columns."""
    with open(os.path.join(folder, name), encoding='utf-8') as f:
        lines = (line.rstrip('\n').split('\t') for line in f if not line.startswith('#'))
        next(lines)
        yield from lines


def pairs(text):
    return [] if text == '-' else [tuple(int(x) for x in p.split(':')) for p in text.split(',')]


def stat_names(im):
    """Stat number -> name: the game's numbering (stat-curves.json) with the public names."""
    with open(os.path.join(im.REPO, 'ps4', 'fixtures', '56578', 'items', 'stat-curves.json'), encoding='utf-8') as f:
        numbers = {r['hash']: r['index'] for r in json.load(f)['data']}
    with gzip.open(os.path.join(im.MANIFEST, 'd1-manifest-strings-en.json.gz')) as f:
        named = json.load(f).get('DestinyStatDefinition', {})
    return {numbers[int(h)]: d['statName'] for h, d in named.items() if int(h) in numbers and d.get('statName')}


def gear(im, items):
    """{content: {...}}: every gun, armour piece, sparrow and shader with a name, its slot, models, colours and stats.
    A sparrow's "object" is its body and the way it drives in one."""
    folder = os.path.join(im.REPO, 'ps4', 'fixtures', '56578', 'items')
    out = {}
    for r in rows(folder, 'item-art-arrangement.tsv'):
        content, cls, model, slot = int(r[0]), int(r[3]), int(r[4]), int(r[5])
        item = items.get(content)
        if not item or not item.get('name') or slot not in MADE_SLOTS:
            continue
        g = out.setdefault(content, {
            'content': content, 'hash': item['hash'], 'name': item['name'], 'type': item.get('type') or '', 'rarity': item.get('rarity') or '',
            'cls': item.get('cls') or 'Any', 'icon': item.get('icon_file') or '', 'slot': slot, 'models': [NO_MODEL] * 3,
            'object': int(r[8]) if slot == SPARROW_SLOT else NO_OBJECT, 'givable': bool(item.get('givable')), 'dyes': [], 'locked': [], 'stats': []})
        if cls < 3:
            g['models'][cls] = model
    for name, key in (('item-default-dyes.tsv', 'dyes'), ('item-locked-dyes.tsv', 'locked'), ('weapon-base-stats.tsv', 'stats')):
        for content, text in rows(folder, name):
            if int(content) in out:
                out[int(content)][key] = pairs(text)
    return out


def limits(guns):
    """Stat number -> the largest value any gun of the game has."""
    most = {}
    for g in guns:
        if g['slot'] in WEAPON_SLOTS:
            for k, v in g['stats']:
                most[k] = max(v, most.get(k, 0))
    return {k: v for k, v in most.items() if k not in LEVEL_STATS}


class OneNode:
    """The grid reader narrowed to one node, so that rebuild_perks' own functions say what is in it."""

    def __init__(self, tg, d, node):
        self.NO_SET, self.ABILITY_LIST, self.lists_in = tg.NO_SET, tg.ABILITY_LIST, tg.lists_in
        self.grid = None, d, [dict(node, index=0)]

    def read_grid(self, _):
        return self.grid


def node_bytes(d, node):
    """What a node says, cut out of its grid: the same in every grid that has the node. 8 bytes in front, where a list's length may lie."""
    return bytes(d[node['steps'] - 8:node['end']])


def step_contents(rp, tg, body, roll, step):
    """(perk numbers, ability options) of one step of one node (`node_bytes`)."""
    one = OneNode(tg, body, {'steps': 8, 'end': len(body), 'roll': roll})
    return rp.perks_for_spec(one, f'0:0={step + 1}', 32), sorted({(o, r) for o, r in rp.ability_options_for_spec(one, '0:0')})


def perk_id(where, name, perks, options):
    """The same on every PC with this build, so that a shared item can name its perks."""
    return hashlib.sha256(json.dumps([where, name, list(perks), [list(o) for o in options]]).encode()).hexdigest()[:12]


def add_perks(found, users, texts, base, read, where):
    """Put every named step of one grid into `found`. `users`: the items that have this grid. `read(node, step)` -> contents."""
    for i, node in enumerate(base.get('nodes', [])):
        named = texts[i] if i < len(texts) and texts[i] else {}
        for k, step in enumerate(node.get('steps') or []):
            text = (named.get('steps') or [])[k:k + 1]
            name = ((text and text[0]) or {}).get('nodeStepName')
            if not name:
                continue
            perks, options = read(node.get('nodeIndex', i), k)
            if not perks and not options:
                continue
            key = perk_id(where, name, perks, options)
            p = found.setdefault(key, {'id': key, 'where': where, 'name': name, 'about': text[0].get('nodeStepDescription') or '',
                                       'icon': os.path.basename(step.get('icon') or ''), 'perks': list(perks), 'options': [list(o) for o in options],
                                       'types': [], 'items': [], 'exotic': False, 'classes': []})
            for u in users:
                exotic = u['rarity'] == 'Exotic'
                if u['type'] and u['type'] not in p['types']:
                    p['types'].append(u['type'])
                if u['cls'] in CLASSES and u['cls'] not in p['classes']:
                    p['classes'].append(u['cls'])
                if u['name'] not in p['items'] and (exotic or len(p['items']) < 4):
                    p['items'].insert(0 if exotic else len(p['items']), u['name'])
                p['exotic'] = p['exotic'] or exotic


def cache_grids(im, tags, say):
    """Read the grids that are not there yet out of the game with the project's codec, which stays open for all of them."""
    folder = os.path.join(im.STAGING, 'content-cache')
    os.makedirs(folder, exist_ok=True)
    missing = [t for t in tags if not os.path.exists(os.path.join(folder, f'{t:08x}.bin'))]
    for n, tag in enumerate(missing):
        if n % 20 == 0:
            say(f'Reading perks out of your game: {n} of {len(missing)}')
        im._served(['oodle', 'entry', '--tag', f'{tag:#010x}', '-o', os.path.join(folder, f'{tag:08x}.bin')])


def build_perks(im, items, say):
    """Every perk of guns, armour, sparrows and subclasses: [{id, where, name, about, icon, perks, options, types, items, exotic, classes}]."""
    os.environ.update(D1_ORACLE=im._oracle_path(), D1_EBOOT=im._plain_eboot(), D1_PKGDIR=im.PKGDIR, D1_STAGING=im.STAGING)
    import rebuild_perks as rp
    tg = rp.load_talent_grid()
    # Every grid asks for the same table and looks after the table of costs, which nothing here needs: once is enough.
    tg.entry, tg.cache_requirements = functools.lru_cache(maxsize=4)(tg.entry), lambda: None
    with gzip.open(os.path.join(im.MANIFEST, 'd1-manifest-base.json.gz')) as f:
        base = json.load(f)
    with gzip.open(os.path.join(im.MANIFEST, 'd1-manifest-strings-en.json.gz')) as f:
        texts = json.load(f).get('DestinyTalentGridDefinition', {})
    folder = os.path.join(im.REPO, 'ps4', 'fixtures', '56578', 'items')
    index = {int(grid): int(number) for number, grid in rows(folder, 'talent-grid-index.tsv')}
    slots = {int(r[0]): int(r[5]) for r in rows(folder, 'item-art-arrangement.tsv')}
    by_grid = {}
    for content, item in items.items():
        slot = slots.get(content)
        if item.get('hash') and item.get('name') and (slot in WEAPON_SLOTS or slot in OWN_PERKS):
            grid = base['DestinyInventoryItemDefinition'].get(str(int(item['hash'], 16)), {}).get('talentGridHash')
            if grid in index:
                by_grid.setdefault((grid, 'gun' if slot in WEAPON_SLOTS else 'worn'), []).append(item)
    cache_grids(im, sorted({tg.definition_tag(index[g]) for g, _ in by_grid}), say)
    found, done = {}, {}
    for n, ((grid, where), users) in enumerate(sorted(by_grid.items())):
        if n % 100 == 0:
            say(f'Sorting the perks: {n} of {len(by_grid)}')
        definition = base['DestinyTalentGridDefinition'].get(str(grid))
        if not definition:
            continue
        try:
            _, d, nodes = tg.read_grid(index[grid])
        except (SystemExit, OSError, struct.error, StopIteration) as e:
            say(f'perks of grid {grid} not read: {e}')
            continue

        def read(node, step):
            if node >= len(nodes):
                return [], []
            key = node_bytes(d, nodes[node]), nodes[node]['roll'], step
            if key not in done:
                done[key] = step_contents(rp, tg, *key)
            return done[key]
        add_perks(found, sorted(users, key=lambda u: u['rarity'] != 'Exotic'), texts.get(str(grid), {}).get('nodes', []), definition, read, where)
    return sorted(found.values(), key=lambda p: (p['name'].lower(), p['id']))


def perks(im, items, say=lambda text: None):
    """The kept list of perks, made on the first call (a few minutes)."""
    path = os.path.join(im.DATA, 'item-maker-perks.json')
    try:
        with open(path, encoding='utf-8') as f:
            kept = json.load(f)
        if kept['shape'] == KEPT and kept['perks']:
            return kept['perks']
    except (OSError, ValueError, KeyError, TypeError):
        pass
    made = build_perks(im, items, say)
    if made:
        with open(path + '.tmp', 'w', encoding='utf-8') as f:
            json.dump({'shape': KEPT, 'perks': made}, f)
        os.replace(path + '.tmp', path)
    return made
