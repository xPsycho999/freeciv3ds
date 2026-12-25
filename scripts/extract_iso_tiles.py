#!/usr/bin/env python3
"""Cut the amplio2 tileset into the two sprite sheets of the isometric view.

Writes 3ds_port/gfx/iso/*.png, iso_terrain.t3s, iso_objects.t3s and the
generated header 3ds_port/source/iso_sprites.h. Needs only Pillow. The same
input gives the same bytes, so a second run changes no file.

  scripts/extract_iso_tiles.py [DATA_DIR]     write the files (default freeciv/data)
  scripts/extract_iso_tiles.py --check [DIR]  compare with the files on disk and,
                                              if make has run, with tex3ds's headers

Sprites are scaled to 2/3: a 96x48 diamond becomes 64x32. Sprite names and
family order are fixed here. The header holds the first index of each family.
"""
import argparse
import io
import os
import re
import sys

from PIL import Image, ImageChops

REPO = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
GFX_DIR = os.path.join(REPO, '3ds_port', 'gfx')
ISO_DIR = os.path.join(GFX_DIR, 'iso')
HEADER = os.path.join(REPO, '3ds_port', 'source', 'iso_sprites.h')
BUILD_DIR = os.path.join(REPO, '3ds_port', 'build')
RENDER_C = os.path.join(REPO, '3ds_port', 'source', 'render.c')

SCALE_NUM, SCALE_DEN = 2, 3          # 96x48 becomes 64x32
TILE_W, TILE_H = 64, 32              # the isometric box, see view.h
ALPHA_CUT = 8                        # below this alpha a piece pixel is fully clear

TERRAINS = ['grassland', 'plains', 'desert', 'tundra', 'swamp', 'jungle',
            'hills', 'forest', 'mountains', 'arctic']   # TerrainType order, without ocean
RELIEF = ['hills', 'mountains', 'forest', 'jungle']
DIRS8 = ['n', 'ne', 'e', 'se', 's', 'sw', 'w', 'nw']
STYLE_LIMIT = 5                      # city_<style>_0..4 and wall_<style>_0..4
LETTERS = 'lsd'                      # land, shallow, deep: index 0, 1, 2

SHEET_TERRAIN = 'iso_terrain'
SHEET_OBJECTS = 'iso_objects'

# Colours of the outlines, as render.c draws them.
COLOR_BORDER = (255, 255, 255, 255)
COLOR_SELECT = (0xFF, 0xF0, 0x30, 255)
COLOR_GOTO = (0xFF, 0xA0, 0x20, 255)


# --- spec files -----------------------------------------------------------

def strip_comments(text):
    """Remove ';' comments, but not a ';' inside a quoted tag."""
    out = []
    for line in text.split('\n'):
        quoted = False
        kept = []
        for ch in line:
            if ch == '"':
                quoted = not quoted
            if ch == ';' and not quoted:
                break
            kept.append(ch)
        out.append(''.join(kept))
    return '\n'.join(out)


def parse_spec(path):
    """Return (gfx png path, [grid dict]) for one amplio2 spec file.

    A grid entry is 'row, column, "tag", "tag" ...'. The tags may wrap over
    several lines, so entries are read as a token stream: an integer starts a
    new entry once the current one has tags.
    """
    text = strip_comments(open(path, encoding='utf-8').read())
    gfx = re.search(r'gfx\s*=\s*"([^"]+)"', text).group(1)
    grids = []
    for section in re.split(r'^(?=\[)', text, flags=re.M):
        head = re.match(r'\[(grid_\w+)\]', section)
        if not head:
            continue
        grid = {'name': head.group(1)}
        for key in ('x_top_left', 'y_top_left', 'dx', 'dy', 'pixel_border'):
            m = re.search(r'^\s*' + key + r'\s*=\s*(\d+)', section, re.M)
            grid[key] = int(m.group(1)) if m else 0
        start = section.index('tiles = {') + len('tiles = {')
        body = section[start:section.index('}', start)]
        tokens = re.findall(r'"[^"]*"|-?\d+', body)
        if tokens[:3] != ['"row"', '"column"', '"tag"']:
            raise SystemExit('%s: %s has no row, column, tag header' % (path, head.group(1)))
        entries, cur = [], None
        for tok in tokens[3:]:
            if tok.startswith('"'):
                if cur is None:
                    raise SystemExit('%s: tag before a row number' % path)
                cur['tags'].append(tok[1:-1])
            elif cur is None or cur['tags'] or cur['col'] is not None:
                cur = {'row': int(tok), 'col': None, 'tags': []}
                entries.append(cur)
            else:
                cur['col'] = int(tok)
        for e in entries:
            if e['col'] is None or not e['tags']:
                raise SystemExit('%s: incomplete entry for row %s' % (path, e['row']))
        grid['entries'] = entries
        grids.append(grid)
    return os.path.join(os.path.dirname(os.path.dirname(path)), gfx + '.png'), grids


class Sprites:
    """All amplio2 cells, by tag. A tag may end in ':0' in the spec; both forms are looked up."""

    def __init__(self, data_dir):
        self.cells = {}      # tag -> (png path, x, y, w, h)
        self.images = {}
        spec_dir = os.path.join(data_dir, 'amplio2')
        for name in sorted(os.listdir(spec_dir)):
            if not name.endswith('.spec'):
                continue
            png, grids = parse_spec(os.path.join(spec_dir, name))
            for g in grids:
                for e in g['entries']:
                    for tag in e['tags']:
                        if tag in self.cells:
                            raise SystemExit('tag %s is in two places' % tag)
                        x = g['x_top_left'] + (g['dx'] + g['pixel_border']) * e['col']
                        y = g['y_top_left'] + (g['dy'] + g['pixel_border']) * e['row']
                        self.cells[tag] = (png, x, y, g['dx'], g['dy'])

    def has(self, tag):
        return self.find(tag) is not None

    def find(self, tag):
        for t in (tag, tag + ':0'):
            if t in self.cells:
                return t
        return None

    def cell(self, tag):
        """The native RGBA cell for a tag. Missing tags stop the run."""
        found = self.find(tag)
        if found is None:
            raise SystemExit('amplio2 has no sprite %s' % tag)
        png, x, y, w, h = self.cells[found]
        if png not in self.images:
            self.images[png] = Image.open(png).convert('RGBA')
        return self.images[png].crop((x, y, x + w, y + h))


# --- scaling -----------------------------------------------------------------

def scaled_size(w, h):
    return (round(w * SCALE_NUM / SCALE_DEN), round(h * SCALE_NUM / SCALE_DEN))


def scale_premultiplied(img, size):
    """Scale with premultiplied alpha, so a clear pixel adds no colour."""
    pm = img.convert('RGBa').resize(size, Image.BOX)
    return pm.convert('RGBA')


def piece(img):
    """A sprite that sits on the map: units, cities, resources, relief.

    Premultiplied scaling stops a white or dark halo at the edge. Pixels with
    alpha below ALPHA_CUT become clear, because the console draws nearest-neighbour.
    """
    out = scale_premultiplied(img, scaled_size(*img.size)).load()
    res = Image.new('RGBA', scaled_size(*img.size))
    px = res.load()
    for y in range(res.height):
        for x in range(res.width):
            r, g, b, a = out[x, y]
            px[x, y] = (r, g, b, a) if a >= ALPHA_CUT else (0, 0, 0, 0)
    return res


def owns(x, y):
    """True if box pixel (x, y) belongs to tile (0, 0) in view_world_to_tile().

    The box of tile (0, 0) starts at world (-32, 0), see view_tile_to_world().
    The same integer formula as view.c, so neighbouring diamonds cover each pixel once.
    """
    wx, wy = x - TILE_W // 2, y
    return (floor_div(wx + 2 * wy, TILE_W) == 0 and floor_div(2 * wy - wx, TILE_W) == 0)


def floor_div(a, b):
    return a // b  # Python's // is floor division, as view.c's floor_div()


OWNED = [(x, y) for y in range(TILE_H) for x in range(TILE_W) if owns(x, y)]
OWNED_SET = set(OWNED)


def diamond(img):
    """A full-tile fill: ground, ocean, fog or darkness.

    The colour is scaled with premultiplied alpha. Then a hard 64x32 diamond
    mask is applied, so that neighbours meet without a gap. Clear pixels inside
    the mask take the colour of their opaque neighbours. Without this, the edge
    would show a dark or light line.
    """
    scaled = scale_premultiplied(img, (TILE_W, TILE_H))
    px = scaled.load()
    fill_alpha = max(px[x, y][3] for x, y in OWNED)
    for _ in range(8):
        todo = [(x, y) for x, y in OWNED if px[x, y][3] == 0]
        if not todo:
            break
        colours = {}
        for x, y in todo:
            acc = [0, 0, 0]
            n = 0
            for dx in (-1, 0, 1):
                for dy in (-1, 0, 1):
                    q = (x + dx, y + dy)
                    if q in OWNED_SET and px[q][3] > 0:
                        for i in range(3):
                            acc[i] += px[q][i]
                        n += 1
            if n:
                colours[(x, y)] = tuple(v // n for v in acc)
        for (x, y), c in colours.items():
            px[x, y] = (c[0], c[1], c[2], 0)
    out = Image.new('RGBA', (TILE_W, TILE_H), (0, 0, 0, 0))
    po = out.load()
    for x, y in OWNED:
        r, g, b, a = px[x, y]
        po[x, y] = (r, g, b, fill_alpha)
    return out


QUARTERS = {
    'n': (32, 0, 64, 16),   # upper right: the neighbour to the north
    'e': (32, 16, 64, 32),  # lower right
    's': (0, 16, 32, 32),   # lower left
    'w': (0, 0, 32, 16),    # upper left
}


def quarter(full, box, mask=None):
    """A 32x16 part of a full-tile sprite, optionally cut with an alpha mask."""
    part = full.crop(box)
    if mask is not None:
        alpha = ImageChops.multiply(part.getchannel('A'), mask.crop(box))
        part.putalpha(alpha)
    return part


def dither_mask(data):
    """The dither tile's alpha at the 64x32 scale."""
    alpha = data.getchannel('A')
    return alpha.resize((TILE_W, TILE_H), Image.BOX)


def edge_distance(x, y):
    """Distance in pixels, inside the diamond, to each of the four edges.

    Uses pixel centres. The keys are the direction of the neighbour across the
    edge: n is the upper right edge, e the lower right, s the lower left and w
    the upper left. The edges run between the four diamond corners.
    """
    cx, cy = x + 0.5, y + 0.5
    root5 = 5 ** 0.5
    return {
        'n': (32 + 2 * cy - cx) / root5,
        'e': (96 - cx - 2 * cy) / root5,
        's': (cx - 2 * cy + 32) / root5,
        'w': (cx + 2 * cy - 32) / root5,
    }


def outline(color, edges, inner_min, inner_max, mode):
    """A one- or two-pixel line inside the diamond.

    mode 'edge' draws one edge named in `edges`. mode 'all' draws the
    whole outline. Distances are measured from the edge, inward, in pixels.
    """
    img = Image.new('RGBA', (TILE_W, TILE_H), (0, 0, 0, 0))
    px = img.load()
    for x, y in OWNED:
        d = edge_distance(x, y)
        if mode == 'edge':
            dist = d[edges]
        else:
            dist = min(d.values())
        if inner_min <= dist < inner_max:
            px[x, y] = color
    return img


# --- ruleset and unit data -----------------------------------------------------

def read_units(data_dir):
    """Return [(section name, rule name, graphic, graphic_alt)] in ruleset order."""
    text = open(os.path.join(data_dir, 'classic', 'units.ruleset'), encoding='utf-8').read()
    units = []
    for section in re.split(r'^(?=\[)', text, flags=re.M):
        head = re.match(r'\[unit_(\w+)\]', section)
        if not head:
            continue

        def field(key):
            m = re.search(r'^' + key + r'\s*=\s*"([^"]*)"', section, re.M)
            return m.group(1) if m else None
        name = re.search(r'^name\s*=\s*_\("(?:\?[^:"]*:)?([^"]*)"\)', section, re.M).group(1)
        units.append((head.group(1), name, field('graphic'), field('graphic_alt')))
    return units


def read_city_styles(sprites):
    """Style names from the city tags of cities.spec, in file order."""
    styles = []
    for tag in sprites.cells:
        m = re.fullmatch(r'city\.(\w+)_city_0', tag)
        if m and m.group(1) not in styles:
            styles.append(m.group(1))
    return styles


def read_resource_tags():
    """The ts.* tags of render.c's g_resource_sprites table."""
    text = open(RENDER_C, encoding='utf-8').read()
    table = text[text.index('g_resource_sprites[] = {'):]
    table = table[:table.index('};')]
    return re.findall(r'\{ "(ts\.\w+)"', table)


def read_tilespec_ints(data_dir):
    """Offsets that place units and cities, from amplio2.tilespec, unscaled."""
    text = open(os.path.join(data_dir, 'amplio2.tilespec'), encoding='utf-8').read()
    values = {}
    for key in ('normal_tile_height', 'unit_offset_x', 'unit_offset_y',
                'city_offset_x', 'city_offset_y'):
        values[key] = int(re.search(r'^\s*' + key + r'\s*=\s*(-?\d+)', text, re.M).group(1))
    return values


# --- the sprite list ------------------------------------------------------------

class Item:
    def __init__(self, sheet, family, name, img, offset=(0, 0)):
        self.sheet = sheet
        self.family = family      # the header defines ISO_<FAMILY>: first index
        self.name = name          # the PNG basename and the tex3ds name
        self.img = img
        self.offset = offset      # for units and cities: see draw_offset()


def draw_offset(sprite_w, sprite_h, top_x, top_y):
    """Offset from the default placement (bottom centre of the box).

    The default top-left is ((64 - w) // 2, 32 - h). The offset is the real top-left minus this.
    """
    return (top_x - (TILE_W - sprite_w) // 2, top_y - (TILE_H - sprite_h))


def build_items(data_dir, sprites):
    items = []
    tile = read_tilespec_ints(data_dir)
    # Units and cities sit on a full sprite whose top is half a tile above the box:
    # the full height is 3/2 of the tile height, so the top is at height - full.
    full_top = tile['normal_tile_height'] - 3 * tile['normal_tile_height'] // 2

    # Ocean: 81 corner combinations, n, e, s, w. The all-land one stays empty.
    for n in LETTERS:
        for e in LETTERS:
            for s in LETTERS:
                for w in LETTERS:
                    name = 'ocean_' + n + e + s + w
                    if n + e + s + w == 'llll':
                        img = Image.new('RGBA', (TILE_W, TILE_H), (0, 0, 0, 0))
                    else:
                        img = diamond(sprites.cell('t.l0.cellgroup_%s_%s_%s_%s' % (n, e, s, w)))
                    items.append(Item(SHEET_TERRAIN, 'ocean', name, img))

    ground = {}
    for t in TERRAINS:
        ground[t] = diamond(sprites.cell('t.l0.%s1' % t))
        items.append(Item(SHEET_TERRAIN, 'ground', 'ground_' + t, ground[t]))

    # Blend: the neighbour's ground, cut to the quarter that faces it.
    dither = dither_mask(sprites.cell('t.dither_tile'))
    for t in TERRAINS:
        for d in ('n', 'e', 's', 'w'):
            items.append(Item(SHEET_TERRAIN, 'blend', 'blend_%s_%s' % (t, d),
                              quarter(ground[t], QUARTERS[d], dither)))

    for t in RELIEF:
        for k in range(16):
            tag = 't.l1.%s_n%de%ds%dw%d' % (t, k & 1, (k >> 1) & 1, (k >> 2) & 1, (k >> 3) & 1)
            items.append(Item(SHEET_TERRAIN, 'relief_' + t, 'relief_%s_%02d' % (t, k),
                              piece(sprites.cell(tag))))

    for k in range(16):
        tag = 'road.river_s_n%de%ds%dw%d:0' % (k & 1, (k >> 1) & 1, (k >> 2) & 1, (k >> 3) & 1)
        items.append(Item(SHEET_TERRAIN, 'river', 'river_%02d' % k, piece(sprites.cell(tag))))
    for d in ('n', 'e', 's', 'w'):
        items.append(Item(SHEET_TERRAIN, 'outlet', 'outlet_' + d,
                          piece(sprites.cell('road.river_outlet_%s:0' % d))))

    # amplio2 has one sprite each, not one per neighbour pattern.
    for family in ('irrigation', 'farmland'):
        items.append(Item(SHEET_TERRAIN, family, family, piece(sprites.cell('tx.%s:0' % family))))

    for family, prefix in (('road', 'road.road'), ('rail', 'road.rail'), ('maglev', 'road.maglev')):
        for d in DIRS8:
            items.append(Item(SHEET_TERRAIN, family, '%s_%s' % (family, d),
                              piece(sprites.cell('%s_%s:0' % (prefix, d)))))
        items.append(Item(SHEET_TERRAIN, family, family + '_isolated',
                          piece(sprites.cell('%s_isolated:0' % prefix))))

    items.append(Item(SHEET_TERRAIN, 'fog', 'fog', diamond(sprites.cell('tx.fog'))))
    # tx.darkness is the dither tile: its alpha is the pattern, so don't fill it.
    black = Image.new('RGBA', (TILE_W, TILE_H), (0, 0, 0, 255))
    dark = dither_mask(sprites.cell('tx.darkness'))
    for d in ('n', 'e', 's', 'w'):
        items.append(Item(SHEET_TERRAIN, 'dark', 'dark_' + d, quarter(black, QUARTERS[d], dark)))

    # --- objects sheet ---
    for tag in read_resource_tags():
        if sprites.has(tag):
            items.append(Item(SHEET_OBJECTS, 'resource', tag.replace('ts.', 'ts_', 1),
                              piece(sprites.cell(tag))))
    for name in ('mine', 'oil_mine', 'oil_rig', 'village', 'pollution', 'fallout'):
        items.append(Item(SHEET_OBJECTS, name, name, piece(sprites.cell('tx.%s:0' % name))))
    for base, layer, prefix in (('fortress', 'bg', 'base'), ('fortress', 'fg', 'base'),
                                ('airbase', 'mg', 'base'), ('buoy', 'mg', 'base'),
                                ('ruins', 'mg', 'extra')):
        tag = '%s.%s_%s:0' % (prefix, base, layer)
        if sprites.has(tag):
            name = '%s_%s' % (base, layer)
            items.append(Item(SHEET_OBJECTS, name, name, piece(sprites.cell(tag))))

    for d in ('n', 'e', 's', 'w'):
        items.append(Item(SHEET_OBJECTS, 'border', 'border_' + d,
                          outline(COLOR_BORDER, d, 1.0, 3.0, 'edge')))
    items.append(Item(SHEET_OBJECTS, 'select', 'select', outline(COLOR_SELECT, None, 0.0, 2.0, 'all')))
    items.append(Item(SHEET_OBJECTS, 'goto', 'goto', outline(COLOR_GOTO, None, 0.0, 2.0, 'all')))

    styles = read_city_styles(sprites)
    for style in styles:
        for k in range(STYLE_LIMIT):
            items.append(Item(SHEET_OBJECTS, 'city', 'city_%s_%d' % (style, k),
                              piece(sprites.cell('city.%s_city_%d' % (style, k)))))
    for style in styles:
        for k in range(STYLE_LIMIT):
            # amplio2's wall sprites already hold the city, so the renderer
            # draws one of city or wall, never both.
            items.append(Item(SHEET_OBJECTS, 'wall', 'wall_%s_%d' % (style, k),
                              piece(sprites.cell('city.%s_wall_%d' % (style, k)))))
    items.append(Item(SHEET_OBJECTS, 'occupied', 'occupied', piece(sprites.cell('cd.occupied'))))
    items.append(Item(SHEET_OBJECTS, 'disorder', 'disorder', piece(sprites.cell('city.disorder'))))

    units = read_units(data_dir)
    unit_list = []
    missing = []
    for section, rule, graphic, alt in units:
        tag = None
        for g in (graphic, alt):
            if g and g != '-':
                # graphic is 'u.<name>', and the spec tag is 'u.<name>_Idle:0'
                base = g[2:] if g.startswith('u.') else g
                if sprites.has('u.%s_Idle' % base):
                    tag = 'u.%s_Idle' % base
                    break
        if tag is None:
            missing.append(rule)
            continue
        img = piece(sprites.cell(tag))
        items.append(Item(SHEET_OBJECTS, 'unit', 'unit_' + section, img))
        unit_list.append((rule, 'unit_' + section))
    return items, styles, unit_list, missing, full_top, tile


# --- output -----------------------------------------------------------------

def png_bytes(img):
    buf = io.BytesIO()
    img.save(buf, format='PNG', optimize=False)
    return buf.getvalue()


def write_sheet_list(sheet_items):
    lines = ['--atlas -f rgba8888 -z auto']
    lines += ['iso/%s.png' % it.name for it in sheet_items]
    return '\n'.join(lines) + '\n'


def families(items):
    """family -> [sheet, first index in that sheet, count]."""
    out = {}
    counters = {}
    for it in items:
        index = counters.get(it.sheet, 0)
        counters[it.sheet] = index + 1
        if it.family not in out:
            out[it.family] = [it.sheet, index, 0]
        out[it.family][2] += 1
    return out


def make_header(items, styles, unit_list, full_top, tile, fam):
    # Per-sheet index of each item.
    per_sheet = {SHEET_TERRAIN: [], SHEET_OBJECTS: []}
    for it in items:
        per_sheet[it.sheet].append(it)
    index_of = {}
    for sheet, lst in per_sheet.items():
        for i, it in enumerate(lst):
            index_of[it.name] = i
    lines = []
    w = lines.append
    w('/* Generated by scripts/extract_iso_tiles.py. Do not edit by hand. */')
    w('#ifndef ISO_SPRITES_H')
    w('#define ISO_SPRITES_H')
    w('')
    w('/* Each ISO_* value is the first index of a family in its sheet.')
    w(' * iso_terrain.t3s: the ground, blend and relief families, rivers, roads, fog.')
    w(' * iso_objects.t3s: resources, buildings, cities, units and outlines.')
    w(' * nesw families take the offset N | E<<1 | S<<2 | W<<3. Ocean takes')
    w(' * n*27 + e*9 + s*3 + w with l=0, s=1, d=2. Roads, rails and maglev take')
    w(' * 0..7 for n, ne, e, se, s, sw, w, nw and 8 for isolated. Dark takes')
    w(' * 0..3 for n, e, s, w.')
    w(' *')
    w(' * Draw a unit or city sprite with its bottom centre at the bottom centre')
    w(' * of the 64x32 box, then add the offset in its table. The default is')
    w(' * x = (64 - w) / 2, y = 32 - h. The sprite size comes from the atlas.')
    w(' *')
    w(' * Cities: a wall sprite already holds the city. Draw wall_* when the city has')
    w(' * walls, and city_* otherwise. Never draw both.')
    w(' *')
    w(' * Relief sprites are bottom aligned too. Mountains are 44 px tall.')
    w(' * An ocean sprite belongs to the corner where four tiles meet, and is centred')
    w(' * on it: for the lower corner of a tile, draw it 16 px below the box top.')
    w(' * Every other tile sprite has its top left at the box top left.')
    w(' */')
    w('')
    order = ['ocean', 'ground', 'blend', 'relief_hills', 'relief_mountains', 'relief_forest',
             'relief_jungle', 'river', 'outlet', 'irrigation', 'farmland', 'road', 'rail',
             'maglev', 'fog', 'dark', 'resource', 'mine', 'oil_mine', 'oil_rig', 'village',
             'pollution', 'fallout', 'fortress_bg', 'fortress_fg', 'airbase_mg', 'buoy_mg',
             'ruins_mg', 'border', 'select', 'goto', 'city', 'wall', 'occupied', 'disorder', 'unit']
    for f in order:
        sheet, first, count = fam[f]
        define = 'ISO_' + f.upper()
        short = 'sheet %s, %d sprite%s' % (sheet, count, '' if count == 1 else 's')
        w('#define %-26s %d  /* %s */' % (define, first, short))
    w('')
    w('/* City styles: tag, first city index, first wall index, offset from the bottom centre. */')
    w('typedef struct {')
    w('    const char *tag;')
    w('    int city;')
    w('    int wall;')
    w('    int dx, dy;')
    w('} IsoCityStyle;')
    w('')
    w('static const IsoCityStyle g_iso_city_styles[] = {')
    city_items = {it.name: it for it in per_sheet[SHEET_OBJECTS] if it.family == 'city'}
    for i, style in enumerate(styles):
        dx, dy = city_items['city_%s_0' % style].offset
        w('    { "city.%s", ISO_CITY + %d, ISO_WALL + %d, %d, %d },'
          % (style, i * STYLE_LIMIT, i * STYLE_LIMIT, dx, dy))
    w('};')
    w('')
    w('/* Resource tags to sprite index, in the iso_objects sheet. */')
    w('typedef struct {')
    w('    const char *tag;')
    w('    int index;')
    w('} IsoNamedSprite;')
    w('')
    w('static const IsoNamedSprite g_iso_resources[] = {')
    res_items = [it for it in per_sheet[SHEET_OBJECTS] if it.family == 'resource']
    for it in res_items:
        w('    { "%s", ISO_RESOURCE + %d },' % (it.name.replace('ts_', 'ts.', 1), index_of[it.name] - fam['resource'][1]))
    w('};')
    w('')
    w('/* Unit rule names to sprite index, with the offset from the bottom centre. */')
    w('typedef struct {')
    w('    const char *rule;')
    w('    int index;')
    w('    int dx, dy;')
    w('} IsoUnitSprite;')
    w('')
    w('static const IsoUnitSprite g_iso_units[] = {')
    for rule, sprite in unit_list:
        it = next(x for x in per_sheet[SHEET_OBJECTS] if x.name == sprite)
        w('    { "%s", %s, %d, %d },' % (rule, 'ISO_UNIT + %d' % (index_of[sprite] - fam['unit'][1]),
                                       it.offset[0], it.offset[1]))
    w('};')
    w('')
    w('#endif /* ISO_SPRITES_H */')
    return '\n'.join(lines) + '\n'


def generate(data_dir):
    sprites = Sprites(data_dir)
    items, styles, unit_list, missing, full_top, tile = build_items(data_dir, sprites)
    # Fill in the unit and city offsets. The rule: the real top-left of the scaled
    # sprite is at unscaled (offset_x, offset_y + full_top) relative to the box,
    # scaled, and rounded.
    for it in items:
        if it.family in ('unit', 'city'):
            pre = 'unit' if it.family == 'unit' else 'city'
            w, h = it.img.size
            tl_x = round(tile[pre + '_offset_x'] * SCALE_NUM / SCALE_DEN)
            tl_y = round((tile[pre + '_offset_y'] + full_top) * SCALE_NUM / SCALE_DEN)
            it.offset = draw_offset(w, h, tl_x, tl_y)
    fam = families(items)
    header = make_header(items, styles, unit_list, full_top, tile, fam)
    per_sheet = {SHEET_TERRAIN: [], SHEET_OBJECTS: []}
    for it in items:
        per_sheet[it.sheet].append(it)
    files = {}
    for sheet, lst in per_sheet.items():
        files[os.path.join(GFX_DIR, sheet + '.t3s')] = write_sheet_list(lst).encode('utf-8')
        for it in lst:
            files[os.path.join(ISO_DIR, it.name + '.png')] = png_bytes(it.img)
    files[HEADER] = header.encode('utf-8')
    return files, per_sheet, fam, styles, unit_list, missing


def check(files, per_sheet):
    """Compare the generated files with the disk, and with tex3ds's headers if they exist."""
    problems = []
    for path, data in files.items():
        if not os.path.exists(path):
            problems.append('missing %s' % os.path.relpath(path, REPO))
        elif open(path, 'rb').read() != data:
            problems.append('differs from the generator: %s' % os.path.relpath(path, REPO))
    for sheet, lst in per_sheet.items():
        header = os.path.join(BUILD_DIR, sheet + '.h')
        if not os.path.exists(header):
            problems.append('no %s (run make -C 3ds_port first)' % os.path.relpath(header, REPO))
            continue
        index = {}
        for m in re.finditer(r'#define\s+(\w+)_idx\s+(\d+)', open(header).read()):
            index[m.group(1)] = int(m.group(2))
        for i, it in enumerate(lst):
            key = '%s_%s' % (sheet, it.name)
            if index.get(key) != i:
                problems.append('%s: tex3ds index %s, expected %d' % (key, index.get(key), i))
    return problems


def main():
    parser = argparse.ArgumentParser(description=__doc__.split('\n')[1])
    parser.add_argument('data_dir', nargs='?', default=os.path.join(REPO, 'freeciv', 'data'),
                        help='the Freeciv data folder (default: freeciv/data)')
    parser.add_argument('--check', action='store_true',
                        help='compare with the files on disk and with the tex3ds headers')
    args = parser.parse_args()

    files, per_sheet, fam, styles, unit_list, missing = generate(args.data_dir)
    for rule in missing:
        print('no amplio2 sprite for unit: %s' % rule)

    if args.check:
        problems = check(files, per_sheet)
        for p in problems:
            print('FAIL', p)
        if problems:
            return 1
        print('OK: %d files match, %d sprites in iso_terrain, %d in iso_objects'
              % (len(files), len(per_sheet[SHEET_TERRAIN]), len(per_sheet[SHEET_OBJECTS])))
        return 0

    os.makedirs(ISO_DIR, exist_ok=True)
    for stale in os.listdir(ISO_DIR):
        if stale.endswith('.png'):
            os.remove(os.path.join(ISO_DIR, stale))
    for path, data in files.items():
        with open(path, 'wb') as f:
            f.write(data)
    print('wrote %d sprites in iso_terrain, %d in iso_objects, %d units, %d city styles'
          % (len(per_sheet[SHEET_TERRAIN]), len(per_sheet[SHEET_OBJECTS]),
             len(unit_list), len(styles)))
    return 0


if __name__ == '__main__':
    sys.exit(main())
