#!/usr/bin/env python3
"""Build every 3DS asset from the pinned upstream Mindustry checkout.

Outputs
  <gen>/content_gen.hpp / content_gen.cpp  content tables (blocks, items, units)
  <gfx>/*.t3s + png                        sprite sheets for tex3ds (16 px / tile)
  <romfs>/maps/*.m3d                       sector maps converted from .msav
  <romfs>/lang/<code>.txt                  strings taken from Mindustry bundles

Nothing here is hand-tuned gameplay data: values come from the Java sources
(content definitions + class field defaults) of upstream/Mindustry.
"""
import argparse
import json
import os
import re
import struct
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import javacontent as jc  # noqa: E402
import msav  # noqa: E402

try:
    from PIL import Image
except ImportError:  # pragma: no cover
    sys.exit("Pillow is required: pip install pillow (or apt install python3-pil)")

SCALE = 0.5          # upstream sprites are 32 px per tile, the 3DS port uses 16 px
SHEET_MAX = 1024     # PICA200 texture size limit
TEAM_DERELICT, TEAM_SHARDED, TEAM_CRUX = 0, 1, 2

# Sectors converted from upstream maps, in campaign order (SectorPresets.java).
SECTORS = ["groundZero", "frozenForest", "craters", "ruinousShores", "stainedMountains"]

# Buildable blocks the native engine implements, keyed by Blocks.java field.
# value: engine behaviour type
BUILDABLE = {
    "conveyor": "Conveyor", "titaniumConveyor": "Conveyor",
    "junction": "Junction", "router": "Router", "distributor": "Router",
    "sorter": "Sorter", "invertedSorter": "Sorter",
    "overflowGate": "OverflowGate", "underflowGate": "OverflowGate",
    "itemBridge": "Bridge",
    "mechanicalDrill": "Drill", "pneumaticDrill": "Drill",
    "graphitePress": "Crafter", "siliconSmelter": "Crafter", "kiln": "Crafter",
    "pulverizer": "Crafter", "pyratiteMixer": "Crafter", "blastMixer": "Crafter",
    "combustionGenerator": "ConsumeGen",
    "powerNode": "PowerNode", "battery": "Battery",
    "solarPanel": "Solar", "largeSolarPanel": "Solar",
    "mechanicalPump": "Pump", "conduit": "Conduit", "liquidTank": "LiquidRouter",
    # 0.4 lot 1: transport and liquids
    "unloader": "Unloader", "armoredConveyor": "Conveyor", "plastaniumConveyor": "StackConveyor", "phaseConveyor": "Bridge",
    "liquidRouter": "LiquidRouter", "liquidJunction": "LiquidJunction",
    "bridgeConduit": "LiquidBridge", "phaseConduit": "LiquidBridge",
    "pulseConduit": "Conduit", "platedConduit": "Conduit",
    "rotaryPump": "Pump", "impulsePump": "Pump",
    # 0.4 lot 2a: industry / power that fits the single-liquid module
    "laserDrill": "Drill", "blastDrill": "Drill", "batteryLarge": "Battery", "diode": "Diode",
    # 0.4 lot 2b: liquid industry and advanced power
    "cultivator": "Crafter", "sporePress": "Crafter", "plastaniumCompressor": "Crafter",
    "cryofluidMixer": "Crafter", "melter": "Crafter", "separator": "Separator",
    "phaseWeaver": "Crafter", "surgeSmelter": "Crafter", "coalCentrifuge": "Crafter",
    "differentialGenerator": "ConsumeGen", "thoriumReactor": "Reactor",
    "steamGenerator": "ConsumeGen",
    "duo": "ItemTurret", "scatter": "ItemTurret", "hail": "ItemTurret",
    # 0.4 lot 3: defense
    "scorch": "ItemTurret", "salvo": "ItemTurret", "lancer": "PowerTurret", "arc": "PowerTurret",
    "parallax": "TractorBeam", "segment": "PointDefense",
    "plastaniumWall": "Wall", "plastaniumWallLarge": "Wall", "thoriumWall": "Wall", "thoriumWallLarge": "Wall",
    "phaseWall": "Wall", "phaseWallLarge": "Wall", "surgeWall": "Wall", "surgeWallLarge": "Wall",
    "mender": "MendProjector", "mendProjector": "MendProjector", "overdriveProjector": "OverdriveProjector",
    "forceProjector": "ForceProjector",
    "copperWall": "Wall", "copperWallLarge": "Wall",
    "titaniumWall": "Wall", "titaniumWallLarge": "Wall",
    "scrapWall": "Wall", "scrapWallLarge": "Wall", "scrapWallHuge": "Wall",
    "groundFactory": "UnitFactory", "airFactory": "UnitFactory", "additiveReconstructor": "Reconstructor",
    "coreShard": "Core", "coreFoundation": "Core",
    "container": "Storage", "vault": "Storage",
}
UNITS = ["dagger", "flare", "alpha", "beta", "mono", "poly", "mace", "horizon"]
# BlockDef.variant bits: subclass behaviour that shares an engine type
VARIANT = {
    "armoredConveyor": 1,   # ArmoredConveyor.acceptItem: conveyors or from behind only
    "platedConduit": 1 | 2, # ArmoredConduit: same acceptance rule, leaks = false
    "phaseConveyor": 4,     # plain ItemBridge (transportTime), not BufferedItemBridge
}
# Liquids.java fields ported so far (extensible: add oil, cryofluid, slag...)
LIQUIDS = ["water", "oil", "cryofluid", "slag"]
# StatusEffects.java fields ported (unit statuses applied by bullets, fires and floors)
STATUSES = ["burning", "freezing", "wet", "muddy", "melting", "sapped", "tarred", "shocked", "blasted", "slow"]
TURRETS = ("ItemTurret", "PowerTurret", "TractorBeam", "PointDefense")
ENV_FLOOR = {"Floor", "ShallowLiquid", "EmptyFloor", "SteamVent", "AirBlock"}
ENV_OVERLAY = {"OreBlock", "OverlayFloor", "SpawnBlock"}
ENV_WALL = {"StaticWall", "StaticTree", "TreeBlock", "TallBlock", "StaticClusterWall"}
ENV_PROP = {"Prop", "SeaBush"}
CATEGORIES = ["turret", "production", "distribution", "liquid", "power", "defense",
              "crafting", "units", "effect", "logic"]


def ident(name):
    s = re.sub(r"[^0-9a-zA-Z]+", "_", name).strip("_")
    return ("_" + s) if s[:1].isdigit() else s


def cfloat(v):
    v = float(v or 0)
    r = repr(v)
    return (r if ("." in r or "e" in r) else r + ".0") + "f"


# --------------------------------------------------------------------------
class Upstream:
    def __init__(self, root):
        self.root = root
        self.src = os.path.join(root, "core", "src", "mindustry")
        self.sprites = os.path.join(root, "core", "assets-raw", "sprites")
        self.classes = jc.ClassIndex(self.src)
        self.sprite_index = {}
        for d, _, fs in os.walk(self.sprites):
            for f in fs:
                if f.endswith(".png"):
                    self.sprite_index.setdefault(f[:-4], os.path.join(d, f))
        self.block_defs = {d.field: d for d in jc.parse_defs(os.path.join(self.src, "content", "Blocks.java"))}
        self.block_by_name = {d.name: d for d in self.block_defs.values() if d.name}
        self.item_defs = [d for d in jc.parse_defs(os.path.join(self.src, "content", "Items.java"))]
        self.unit_defs = {d.field: d for d in jc.parse_defs(os.path.join(self.src, "content", "UnitTypes.java"))}
        self.sector_defs = {d.field: d for d in jc.parse_defs(os.path.join(self.src, "content", "SectorPresets.java"))}
        self.consts = {"wallHealthMultiplier": 4}
        src = jc.strip_comments(open(os.path.join(self.src, "io", "SaveFileReader.java")).read())
        fb = src[src.index("fallback"):]
        fb = fb[:fb.index(");")]
        pairs = re.findall(r'"([^"]+)"', fb)
        self.fallback = dict(zip(pairs[0::2], pairs[1::2]))

    def sprite(self, name):
        return self.sprite_index.get(name)

    def variants(self, name):
        n = 0
        while self.sprite(name + str(n + 1)):
            n += 1
        return n


# --------------------------------------------------------------------------
class Sprites:
    """Collects sprites, downsamples them and writes tex3ds sheets."""

    def __init__(self, up):
        self.up = up
        self.names = []
        self.index = {}
        self.images = []

    def add(self, name, outline=False, required=True, alias=None):
        key = alias or name
        if key in self.index:
            return self.index[key]
        path = self.up.sprite(name)
        if not path:
            if required:
                raise SystemExit("missing upstream sprite: " + name)
            return -1
        img = Image.open(path).convert("RGBA")
        if outline:
            img = add_outline(img, (0x40, 0x40, 0x49, 255), 3)
        return self.add_image(key, downscale(img, 2))

    def add_derived(self, key, name, fn, outline=False):
        """Full-resolution upstream sprite -> fn(img) -> downscaled sprite."""
        if key in self.index:
            return self.index[key]
        img = Image.open(self.up.sprite(name)).convert("RGBA")
        if outline:
            img = add_outline(img, (0x40, 0x40, 0x49, 255), 3)
        return self.add_image(key, downscale(fn(img), 2))

    def add_image(self, key, img):
        if key in self.index:
            return self.index[key]
        self.index[key] = len(self.names)
        self.names.append(key)
        self.images.append(img)
        return self.index[key]

    def add_icon(self, key, layers, size):
        """Composite icon like tools/Generators.java (block-<name>-full) from Block.icons()
        layers, reduced to the 32x32 UI size by an integer box filter."""
        canvas = compose_icon(self.up, layers, size)
        big = self.add_image("icon-" + key, downscale(canvas, size))
        self.add_image("icon-small-" + key, downscale(canvas, size * 2))  # always big + 1
        return big

    def get(self, name):
        return self.index.get(name, -1)

    def write(self, gfx_dir):
        sdir = os.path.join(gfx_dir, "sprites")
        os.makedirs(sdir, exist_ok=True)
        for old in os.listdir(sdir):  # stale sprites from a previous content set
            if old.endswith(".png"):
                os.remove(os.path.join(sdir, old))
        for old in os.listdir(gfx_dir):
            if old.startswith("sheet") and old.endswith(".t3s"):
                os.remove(os.path.join(gfx_dir, old))
        # sheets by use: citro2d flushes its vertex batch on every texture change, so the world (top
        # screen) and the interface (glyphs, 9-patches, icons, block / item icons) live in different
        # sheets and each screen draws long runs from one sheet. Within a group: greedy split by area.
        budget = SHEET_MAX * SHEET_MAX * 0.70
        ui_prefix = ("glyph-", "nine-", "icon-", "item-")
        groups = [[i for i, n in enumerate(self.names) if not n.startswith(ui_prefix)],
                  [i for i, n in enumerate(self.names) if n.startswith(ui_prefix)]]
        sheets = []
        for members in groups:
            cur, area = [], 0
            for i in members:
                img = self.images[i]
                a = (img.width + 2) * (img.height + 2)
                if cur and area + a > budget:
                    sheets.append(cur); cur, area = [], 0
                cur.append(i); area += a
            if cur:
                sheets.append(cur)
        self.sheet_areas = [sum((self.images[i].width + 2) * (self.images[i].height + 2) for i in m) for m in sheets]
        refs = [None] * len(self.images)
        for s, members in enumerate(sheets):
            lines = ["--atlas -f rgba8888 -z auto --border edge"]  # 1 px colour-matched border: no bleeding between packed sprites
            for local, i in enumerate(members):
                fn = "sprites/%04d_%s.png" % (i, ident(self.names[i]))
                self.images[i].save(os.path.join(gfx_dir, fn))
                lines.append(fn)
                refs[i] = (s, local)
            with open(os.path.join(gfx_dir, "sheet%d.t3s" % s), "w") as f:
                f.write("\n".join(lines) + "\n")
        self.refs = refs
        self.sheet_count = len(sheets)


def downscale(img, factor):
    """Exact box filter in premultiplied alpha. Unlike LANCZOS it cannot create colours
    outside the range of the source pixels (no halos/ringing on pixel art)."""
    if factor == 1:
        return img
    import numpy as np
    w = (img.width + factor - 1) // factor * factor
    h = (img.height + factor - 1) // factor * factor
    if (w, h) != img.size:  # pad symmetrically to a multiple of the factor
        pad = Image.new("RGBA", (w, h))
        pad.paste(img, ((w - img.width) // 2, (h - img.height) // 2))
        img = pad
    a = np.asarray(img).astype(np.float64) / 255
    rgb, al = a[..., :3] * a[..., 3:4], a[..., 3:4]
    def pool(x):
        return x.reshape(h // factor, factor, w // factor, factor, x.shape[-1]).mean(axis=(1, 3))
    prgb, pal = pool(rgb), pool(al)
    out = np.where(pal > 0, prgb / np.maximum(pal, 1e-9), 0)
    res = np.concatenate([out, pal], axis=-1)
    return Image.fromarray(np.clip(np.round(res * 255), 0, 255).astype(np.uint8), "RGBA")


def tint_image(img, rgb):
    """Draw.color multiply (team regions are white/grey masks)."""
    r, g, b, a = img.split()
    mul = [(rgb >> 16) & 255, (rgb >> 8) & 255, rgb & 255]
    r, g, b = [ch.point(lambda v, m=m: v * m // 255) for ch, m in zip((r, g, b), mul)]
    return Image.merge("RGBA", (r, g, b, a))


def add_outline(img, color, radius):
    """Mindustry's packer outlines units/turrets; reproduce it before scaling."""
    pad = radius
    w, h = img.width + pad * 2, img.height + pad * 2
    src = Image.new("RGBA", (w, h)); src.paste(img, (pad, pad))
    a = src.getchannel("A").load()
    out = Image.new("RGBA", (w, h), (0, 0, 0, 0))
    o = out.load()
    r2 = radius * radius
    for y in range(h):
        for x in range(w):
            if a[x, y] > 0:
                continue
            hit = False
            for dy in range(-radius, radius + 1):
                yy = y + dy
                if yy < 0 or yy >= h:
                    continue
                for dx in range(-radius, radius + 1):
                    xx = x + dx
                    if 0 <= xx < w and dx * dx + dy * dy <= r2 and a[xx, yy] > 0:
                        hit = True; break
                if hit:
                    break
            if hit:
                o[x, y] = color
    out.alpha_composite(src)
    # crop back to the original size so sprite centres stay where upstream expects them
    return out.crop((pad, pad, pad + img.width, pad + img.height))


# --------------------------------------------------------------------------
def eval_def(up, d, extra_env=None):
    """Field values of a content definition: class defaults + body assignments."""
    vals, chain = up.classes.defaults(d.cls)
    vals = dict(vals)
    env = dict(up.consts); env.update(vals)
    if extra_env:
        env.update(extra_env)
    for k, v in jc.assignments(d.statements, env):
        vals[k] = v
        env[k] = v
    return vals, chain


def item_field_to_name(up):
    return {d.field: d.name for d in up.item_defs}


def parse_with(up, expr, env, items):
    """Parse `with(Items.copper, 12, ...)` or ItemStack.mult(x.requirements, n)."""
    expr = expr.strip()
    m = re.match(r"ItemStack\.mult\((\w+)\.requirements\s*,\s*([\d.]+)f?\)", expr)
    if m:
        base = env["__reqs"][m.group(1)]
        k = float(m.group(2))
        return [(it, int(round(a * k))) for it, a in base]
    val = jc.evaluate(expr, env)
    return [(items[r.field], int(a)) for r, a in val]


def parse_bullet(up, expr):
    inner = jc.parse_inner_new(expr)
    if not inner:
        return None
    cls, args, body = inner
    vals, _ = up.classes.defaults(cls)
    vals = dict(vals)
    if len(args) >= 1 and args[0]:
        vals["speed"] = jc.evaluate(args[0], {})
    if len(args) >= 2:
        vals["damage"] = jc.evaluate(args[1], {})
    for k, v in jc.assignments(jc.split_top(body, ";"), dict(vals)):
        vals[k] = v
    vals["__class"] = cls
    if cls == "BombBulletType":  # BombBulletType(damage, radius): super(0.7f, 0), splash only
        vals["splashDamage"] = vals.get("speed", 1)
        vals["splashDamageRadius"] = vals.get("damage", 1)
        vals["speed"], vals["damage"] = 0.7, 0.0
        for k, v in jc.assignments(jc.split_top(body, ";"), dict(vals)):
            vals[k] = v
    if cls == "LightningBulletType" and status_name(vals.get("status")) in (None, "none"):
        vals["status"] = "StatusEffects.shocked"  # LightningBulletType(): status = shocked
    if cls == "LaserBulletType" and args and args[0]:  # LaserBulletType(damage): speed 0
        vals["damage"] = jc.evaluate(args[0], {})
        vals["speed"] = 0.0
    if vals.get("lightning", 0) and status_name(vals.get("status")) in (None, "none"):
        vals["status"] = "StatusEffects.shocked"  # BulletType.init(): lightning -> shocked
    if isinstance(vals.get("pierceCap"), (int, float)) and vals["pierceCap"] >= 1:
        vals["pierce"] = True
    lt = vals.pop("lightningType", None)
    if isinstance(lt, str) and lt.strip().startswith("new"):
        vals["__lightning"] = parse_bullet(up, lt)  # LightningBulletType.lightningType (node bullets)
    return vals


def status_name(v):
    if v is None:
        return None
    if isinstance(v, jc.Ref):
        return v.field
    return str(v).split(".")[-1]


def collect_blocks(up, used_env_names):
    items = item_field_to_name(up)
    blocks = []
    reqs_by_field = {}

    def base(d, btype):
        vals, chain = eval_def(up, d)
        b = {"field": d.field, "name": d.name, "type": btype, "class": d.cls, "vals": vals,
             "chain": chain, "reqs": [], "category": None, "visibility": None,
             "consumes": [], "power_use": 0.0, "output": None, "ammo": [], "boost": None,
             # DrawMulti(..., new DrawRegion("-rotator"), new DrawRegion("-top")) layers, in order
             "draw_regions": re.findall(r'new DrawRegion\("([^"]+)"\)', d.body or "")}
        for st in d.statements:
            m = re.match(r"requirements\((.*)\)$", st, re.S)
            if m:
                args = jc.split_top(m.group(1), ",")
                b["category"] = jc.evaluate(args[0], {})
                if len(args) == 3:
                    b["visibility"] = jc.evaluate(args[1], {})
                env = {"__reqs": reqs_by_field}
                b["reqs"] = parse_with(up, args[-1], env, items)
            m = re.match(r"consumeItem\(Items\.(\w+)(?:\s*,\s*(\d+))?\)", st)
            if m and ".boost()" not in st:
                b["consumes"].append((items[m.group(1)], int(m.group(2) or 1)))
            m = re.match(r"consumeItems\((.*)\)$", st, re.S)
            if m:
                b["consumes"] += parse_with(up, m.group(1), {}, items)
            m = re.match(r"consumePower\(([^)]*)\)", st)
            if m:
                b["power_use"] = jc.evaluate(m.group(1), {})
            m = re.match(r"consumePowerBuffered\(([^)]*)\)", st)
            if m:
                b["power_buffer"] = jc.evaluate(m.group(1), {})
            m = re.match(r"consumeLiquid\(Liquids\.(\w+),\s*([^)]*)\)\.boost\(\)", st)
            if m:
                b["boost"] = (m.group(1), jc.evaluate(m.group(2), {}))
            m = re.match(r"consumeLiquid\(Liquids\.(\w+),\s*([^)]*)\)(\.update\(false\))?$", st)
            if m:  # ConsumeLiquid: amount per tick (update(false): the block removes it itself)
                env = dict(vals); env.update(up.consts)
                b["liquid_use"] = (m.group(1), jc.evaluate(m.group(2), env))
            m = re.match(r"outputLiquid\s*=\s*new LiquidStack\(Liquids\.(\w+),\s*(.+)\)$", st)
            if m:  # GenericCrafter.outputLiquid: amount per tick of efficient time
                b["output_liquid"] = (m.group(1), jc.evaluate(m.group(2), {}))
            m = re.match(r"results\s*=\s*(with\(.*\))$", st, re.S)
            if m:  # Separator.results: weighted item table
                b["results"] = parse_with(up, m.group(1), {}, items)
            m = re.match(r"drawer\s*=\s*new DrawMulti\((.*)\)$", st, re.S)
            if m:
                b["drawers"] = jc.split_top(m.group(1), ",")
            if st.startswith("consume(new ConsumeItemFlammable"):
                b["flammable"] = True
            m = re.match(r"outputItem\s*=\s*new ItemStack\(Items\.(\w+),\s*(\d+)\)", st)
            if m:
                b["output"] = (items[m.group(1)], int(m.group(2)))
            m = re.match(r"ammo\((.*)\)$", st, re.S)
            if m:
                args = jc.split_top(m.group(1), ",")
                for i in range(0, len(args), 2):
                    it = jc.evaluate(args[i], {})
                    bl = parse_bullet(up, args[i + 1])
                    b["ammo"].append((items[it.field], bl))
            m = re.match(r"limitRange\(([^)]*)\)$", st)
            if m:  # Turret.limitRange(margin = 9): bullet.lifetime = (range + margin) / speed
                b["limit_range"] = jc.evaluate(m.group(1), {}) if m.group(1).strip() else 9.0
            m = re.match(r"shootType\s*=\s*(new .*)$", st, re.S)
            if m:  # PowerTurret.shootType: a single "ammo" without item
                b["ammo"].append((None, parse_bullet(up, m.group(1))))
            m = re.search(r"consumeCoolant\(([^)]*)\)", st)
            if m:
                b["coolant"] = jc.evaluate(m.group(1), {}) if m.group(1).strip() else 1.0
            m = re.search(r"consumeItem\(Items\.(\w+)\)\.boost\(\)", st)
            if m:  # MendProjector / OverdriveProjector / ForceProjector optional phase or silicon booster
                b["boost_item"] = items[m.group(1)]
            m = re.match(r"attributes\.set\(Attribute\.(\w+),\s*([^)]*)\)$", st)
            if m:  # Floor.attributes (Attribute.heat / spores / water / oil)
                b.setdefault("attrs", {})[m.group(1)] = jc.evaluate(m.group(2), {})
            m = re.match(r"shoot\.(\w+)\s*=\s*(.+)$", st)
            if m:
                b.setdefault("shoot", {})[m.group(1)] = jc.evaluate(m.group(2), {})
        if btype == "UnitFactory":
            # Import the first supported UnitPlan from the pinned Blocks.java.
            # UnitFactory.plans: every UnitPlan whose unit is ported, in upstream order
            plans = []
            for plan in re.finditer(r"new UnitPlan\(UnitTypes\.(\w+),\s*([^,]+),\s*(with\([^)]*\))\)", d.body):
                if plan[1] in UNITS:
                    plans.append((plan[1], jc.evaluate(plan[2], {}), parse_with(up, plan[3], {}, items)))
            if not plans:
                raise ValueError("Missing supported UnitPlan for " + d.name)
            b["plans"] = plans[:3]
            b["factory_unit"] = plans[0][0]
            vals["craftTime"] = plans[0][1]
            b["consumes"] = plans[0][2]
        if btype == "Reconstructor":
            # Reconstructor.upgrades: [from, to] pairs whose two units are ported
            b["upgrades"] = [(a, c) for a, c in re.findall(r"UnitTypes\.(\w+),\s*UnitTypes\.(\w+)", d.body)
                             if a in UNITS and c in UNITS][:4]
        if "limit_range" in b:
            rng = vals.get("range", 80)
            for _, bl in b["ammo"]:
                bl["lifetime"] = (rng + bl.get("rangeChange", 0) + b["limit_range"]) / bl["speed"]
        reqs_by_field[d.field] = b["reqs"]
        return b

    for field, d in up.block_defs.items():
        if field in BUILDABLE:
            blocks.append(base(d, BUILDABLE[field]))
        elif d.name in used_env_names:
            if d.cls in ENV_FLOOR:
                t = "Floor"
            elif d.cls in ENV_OVERLAY:
                t = "Ore" if d.cls == "OreBlock" else "Overlay"
            elif d.cls in ENV_WALL:
                t = "StaticWall"
            elif d.cls in ENV_PROP:
                t = "Prop"
            else:
                continue
            b = base(d, t)
            if d.cls == "OreBlock":
                m = re.match(r"\s*Items\.(\w+)", d.args)
                b["item_drop"] = items[m.group(1)] if m else None
                if not b["name"]:
                    b["name"] = "ore-" + b["item_drop"]
            drop = b["vals"].get("itemDrop")
            if isinstance(drop, jc.Ref):
                b["item_drop"] = items[drop.field]
            ld = b["vals"].get("liquidDrop")
            if isinstance(ld, jc.Ref):
                b["liquid_drop"] = ld.field
            elif d.cls == "ShallowLiquid":
                b["liquid_drop"] = "water"  # ShallowLiquid.set(water / taintedWater, floor): liquidBase.liquidDrop
            blocks.append(b)
        else:
            # requirements of non-ported blocks may still be referenced (ItemStack.mult)
            for st in d.statements:
                m = re.match(r"requirements\((.*)\)$", st, re.S)
                if m:
                    try:
                        reqs_by_field[field] = parse_with(up, jc.split_top(m.group(1), ",")[-1],
                                                          {"__reqs": reqs_by_field}, items)
                    except Exception:
                        pass
    for b in blocks:
        if b["name"] is None:
            raise SystemExit("block without name: " + b["field"])
    return blocks


def collect_items(up):
    out = []
    for d in up.item_defs:
        if d.cls != "Item":
            continue
        vals, _ = eval_def(up, d)
        m = re.search(r'Color\.valueOf\("([0-9a-fA-F]+)"\)', d.args)
        vals["color"] = int(m.group(1)[:6], 16) if m else 0xffffff
        vals["name"] = d.name
        vals["field"] = d.field
        out.append(vals)
    serpulo = ["scrap", "copper", "lead", "graphite", "coal", "titanium", "thorium", "silicon",
               "plastanium", "phaseFabric", "surgeAlloy", "sporePod", "sand", "blastCompound",
               "pyratite", "metaglass"]
    order = {f: i for i, f in enumerate(serpulo)}
    out = [i for i in out if i["field"] in order]
    out.sort(key=lambda i: order[i["field"]])
    return out


def collect_liquids(up):
    out = []
    for d in jc.parse_defs(os.path.join(up.src, "content", "Liquids.java")):
        if d.field not in LIQUIDS:
            continue
        vals, _ = eval_def(up, d)
        m = re.search(r'Color\.valueOf\("([0-9a-fA-F]+)"\)', d.args)
        out.append({"field": d.field, "name": d.name, "color": int(m.group(1)[:6], 16) if m else 0xffffff,
                    "flammability": vals.get("flammability", 0) or 0, "temperature": vals.get("temperature", 0.5) or 0.5,
                    "heatCapacity": vals.get("heatCapacity", 0.5) or 0.5, "coolant": vals.get("coolant", True) is not False})
    out.sort(key=lambda l: LIQUIDS.index(l["field"]))
    return out


def round_amount(n):
    """UI.roundAmount with Arc's Mathf.round(int, step) (integer division)."""
    for lim, step in ((1_000_000_000, 100_000_000), (1_000_000, 100_000), (10_000, 1000), (1000, 100), (100, 100), (10, 10)):
        if n >= lim:
            return (n // step) * step
    return n


def collect_tech(up, blocks):
    """SerpuloTechTree: block nodes with their nearest ported ancestor, SectorComplete objectives
    of ported sectors and Block.researchRequirements()."""
    src = jc.strip_comments(open(os.path.join(up.src, "content", "SerpuloTechTree.java")).read())
    by_field = {b["field"]: b for b in blocks if b.get("category")}
    stack, nodes, i = [], [], 0
    tok = re.compile(r"\b(nodeRoot|nodeProduce|node)\s*\(|\(\)\s*->\s*\{|\{|\}")
    pending = None
    depth_marks = []  # (brace depth of a lambda body, node index)
    depth = 0
    for m in tok.finditer(src):
        t = m.group(0)
        if m.group(1):
            rest = src[m.end():m.end() + 200]
            if m.group(1) == "nodeRoot":
                rest = rest.split(",", 1)[1]
            name = re.match(r"\s*([\w.]+)", rest).group(1)
            args = rest[:rest.find("() ->")] if "() ->" in rest else rest[:rest.find(")")]
            sec = re.search(r"SectorComplete\((\w+)\)", args)
            parent = depth_marks[-1][1] if depth_marks else -1
            nodes.append({"name": name.split(".")[-1], "parent": parent, "sector": sec.group(1) if sec else None})
            pending = len(nodes) - 1
        elif t.startswith("("):  # lambda of the last node call
            depth += 1
            depth_marks.append((depth, pending))
        elif t == "{":
            depth += 1
        elif t == "}":
            if depth_marks and depth_marks[-1][0] == depth:
                depth_marks.pop()
            depth -= 1
    out = []
    index = {}
    for k, n in enumerate(nodes):
        b = by_field.get(n["name"])
        if not b:
            continue
        p = n["parent"]
        while p >= 0 and nodes[p]["name"] not in by_field:
            p = nodes[p]["parent"]
        mul = b["vals"].get("researchCostMultiplier", 1)
        mul = mul if isinstance(mul, (int, float)) else 1
        cost = []
        for it, a in b["reqs"]:
            q = int((60 * mul + (a ** 1.11) * 20 * mul) // 10) * 10  # Mathf.round(float, 10)
            cost.append((it, round_amount(q)))
        index[k] = len(out)
        out.append({"block": b["name"], "parent_node": p, "sector": n["sector"] if n["sector"] in SECTORS else None, "cost": cost})
    for e in out:
        e["parent"] = index.get(e.pop("parent_node"), -1)
    return out


def collect_statuses(up):
    """StatusEffects.java: multipliers, damage, reactions (opposite / affinity) of the ported effects."""
    out = []
    defs = {d.field: d for d in jc.parse_defs(os.path.join(up.src, "content", "StatusEffects.java"))}
    for f in STATUSES:
        d = defs[f]
        vals, _ = eval_def(up, d)
        body = d.body or ""
        m = re.search(r'color\s*=\s*Color\.valueOf\("([0-9a-fA-F]+)"\)', body)
        pal = {"royal": 0x4169e1, "lancerLaser": 0xa9d8ff, "lightishGray": 0xa2a2a2, "sap": 0x665c9f}
        col = int(m.group(1)[:6], 16) if m else 0xffffff
        m2 = re.search(r"color\s*=\s*(?:Color|Pal)\.(\w+)", body)
        if not m and m2:
            col = pal.get(m2.group(1), 0xffffff)
        opp = set()
        for mm in re.finditer(r"opposite\(([^)]*)\)", body):
            opp |= {x.strip() for x in mm.group(1).split(",")}
        aff = set(re.findall(r"affinity\((\w+)", body))
        def n(k, dflt):
            x = vals.get(k, dflt)
            return x if isinstance(x, (int, float)) and not isinstance(x, bool) else dflt
        out.append({"field": f, "name": d.name, "color": col, "damage": n("damage", 0),
                    "speed": n("speedMultiplier", 1), "health": n("healthMultiplier", 1),
                    "dmg": n("damageMultiplier", 1), "reload": n("reloadMultiplier", 1),
                    "transition": n("transitionDamage", 0), "reactive": vals.get("reactive") is True,
                    "permanent": vals.get("permanent") is True, "opp": opp, "aff": aff})
    # opposite() is symmetric (handleOpposite on both sides), affinity() too (affinities.add both ways)
    by = {st["field"]: st for st in out}
    for st in out:
        for o in list(st["opp"]):
            if o in by:
                by[o]["opp"].add(st["field"])
    return out


def collect_units(up):
    out = []
    for f in UNITS:
        d = up.unit_defs[f]
        vals, _ = eval_def(up, d)
        vals["name"] = d.name
        weapon = None
        for st in d.statements:
            m = re.match(r"weapons\.add\((.*)\)$", st, re.S)
            if m and weapon is None:
                inner = jc.parse_inner_new(m.group(1))
                wcls, wargs, wbody = inner
                wv, _ = up.classes.defaults(wcls)
                wv = dict(wv)
                wv["sprite"] = jc.evaluate(wargs[0], {}) if wargs and wargs[0] else None
                for wst in jc.split_top(wbody, ";"):
                    mm = re.match(r"bullet\s*=\s*(new .*)$", wst, re.S)
                    if mm:
                        wv["bullet"] = parse_bullet(up, mm.group(1))
                for k, v in jc.assignments(jc.split_top(wbody, ";"), dict(wv)):
                    if k != "bullet":
                        wv[k] = v
                weapon = wv
        vals["weapon"] = weapon
        body = d.body or ""
        # controller / default command -> engine AI: 1 MinerAI, 2 rebuild (BuilderAI), 3 circling bomber
        vals["ai"] = 1 if "MinerAI" in body else 2 if "rebuildCommand" in body else 3 if vals.get("circleTarget") is True else 0
        tf = re.search(r"targetFlags\s*=\s*new BlockFlag\[\]\{BlockFlag\.(\w+)", body)
        vals["target_flag"] = {"generator": 1, "factory": 2}.get(tf.group(1), 0) if tf else 0
        m = re.search(r"RepairFieldAbility\(([^,]+),\s*([^,]+),\s*([^)]+)\)", body)
        vals["repair"] = tuple(jc.evaluate(x, {}) for x in m.groups()) if m else (0, 0, 0)
        cap = vals.get("itemCapacity", -1)
        if not isinstance(cap, (int, float)) or cap < 0:  # UnitType.init: max(round(hitSize * 4.3, 10), 10)
            hs = vals.get("hitSize", 6) if isinstance(vals.get("hitSize", 6), (int, float)) else 6
            vals["itemCapacity"] = max((int(hs * 4.3) // 10) * 10, 10)
        out.append(vals)
    return out


def collect_sectors(up):
    out = []
    for name in SECTORS:
        d = up.sector_defs[name]
        vals, _ = eval_def(up, d)
        vals["name"] = name
        out.append(vals)
    return out


# --------------------------------------------------------------------------
# Arc "minimal" JSON (unquoted keys/strings) used by map rules

def parse_minjson(s):
    pos = [0]

    def ws():
        while pos[0] < len(s) and s[pos[0]] in " \t\r\n":
            pos[0] += 1

    def value():
        ws()
        c = s[pos[0]]
        if c == "{":
            pos[0] += 1; obj = {}
            while True:
                ws()
                if s[pos[0]] == "}":
                    pos[0] += 1; return obj
                k = token(":")
                ws(); pos[0] += 1  # ':'
                obj[k] = value(); ws()
                if s[pos[0]] == ",":
                    pos[0] += 1
        if c == "[":
            pos[0] += 1; arr = []
            while True:
                ws()
                if s[pos[0]] == "]":
                    pos[0] += 1; return arr
                arr.append(value()); ws()
                if s[pos[0]] == ",":
                    pos[0] += 1
        t = token(",}]")
        if t in ("true", "false"):
            return t == "true"
        if t == "null":
            return None
        try:
            return int(t)
        except ValueError:
            try:
                return float(t)
            except ValueError:
                return t

    def token(stops):
        ws()
        if s[pos[0]] == '"':
            j = pos[0] + 1; out = []
            while s[j] != '"':
                if s[j] == "\\":
                    j += 1
                out.append(s[j]); j += 1
            pos[0] = j + 1
            return "".join(out)
        j = pos[0]
        while j < len(s) and s[j] not in stops:
            j += 1
        t = s[pos[0]:j].strip(); pos[0] = j
        return t

    return value()


def default_waves(up, unit_ids):
    """DefaultWaves.java spawn groups, used when a map defines none."""
    path = os.path.join(up.src, "game", "Waves.java")
    src = jc.strip_comments(open(path).read())
    groups = []
    for m in re.finditer(r"new SpawnGroup\((\w+)\)\s*\{\{(.*?)\}\}", src, re.S):
        g = {"type": m.group(1)}
        for k, v in jc.assignments(jc.split_top(m.group(2), ";"), {"never": 2147483647}):
            g[k] = v
        groups.append(g)
        if len(groups) > 40:
            break
    out = []
    for g in groups:
        t = g["type"]
        if t not in unit_ids:
            continue
        out.append({"type": t, "begin": g.get("begin", 0), "end": g.get("end", 2147483647),
                    "spacing": g.get("spacing", 1), "scaling": g.get("unitScaling", 2147483647),
                    "amount": g.get("unitAmount", 1), "max": g.get("max", 40),
                    "shields": g.get("shields", 0), "shieldScaling": g.get("shieldScaling", 0)})
    return out


default_waves_cache = []


# --------------------------------------------------------------------------
def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--upstream", default="upstream/Mindustry")
    ap.add_argument("--gen", default="build/gen")
    ap.add_argument("--gfx", default="build/gfx")
    ap.add_argument("--romfs", default="romfs")
    ap.add_argument("--skip-sprites", action="store_true", help="tables + maps only (host tests)")
    args = ap.parse_args()

    up = Upstream(args.upstream)
    names = item_field_to_name(up)
    for d in up.block_defs.values():
        if d.name is None and getattr(d, "ore_item_field", None):
            d.name = "ore-" + names[d.ore_item_field]
    up.block_by_name = {d.name: d for d in up.block_defs.values() if d.name}
    maps = {}
    used_env = {"air", "stone", "spawn"}
    for s in SECTORS:
        m = msav.read_msav(os.path.join(args.upstream, "core", "assets", "maps", s + ".msav"))
        for arr in (m.floor, m.overlay, m.block):
            for i, n in enumerate(arr):
                arr[i] = up.fallback.get(n, n)
        maps[s] = m
        used_env |= set(m.floor) | set(m.overlay) | set(m.block)

    blocks = collect_blocks(up, used_env)
    for b in blocks:  # Block.mapColor: average colour of the region (env blocks; buildings use team colours)
        if b["type"] in ("Floor", "Ore", "StaticWall", "Prop"):
            n = b["name"]
            path = up.sprite(n) or up.sprite(n + "1")
            if path:
                import numpy as np
                a = np.asarray(Image.open(path).convert("RGBA")).reshape(-1, 4)
                a = a[a[:, 3] > 128]
                if len(a):
                    r, g, bl = (int(v) for v in a[:, :3].mean(axis=0))
                    b["map_color"] = (r << 16) | (g << 8) | bl
    for b in blocks:  # Block.squareSprite, needed by the simulation tables even without sprites
        if b["type"] not in ("Floor", "Ore", "Overlay", "StaticWall", "Prop") and b.get("vals") is not None:
            layers = icon_layers(up, b)
            canvas = compose_icon(up, layers, int(b["vals"].get("size", 1) or 1))
            b["square"] = canvas.getchannel("A").getextrema()[0] >= int(0.9 * 255)
    items = collect_items(up)
    liquids = collect_liquids(up)
    statuses = collect_statuses(up)
    tech = collect_tech(up, blocks)
    global default_waves_cache
    liquid_ids = {l["field"]: i for i, l in enumerate(liquids)}
    for b in blocks:
        b["liquid_ids"] = liquid_ids
        b["item_ids"] = {it["name"]: i for i, it in enumerate(items)}
    units = collect_units(up)
    sectors = collect_sectors(up)
    item_ids = {it["name"]: i for i, it in enumerate(items)}
    unit_ids = {u["name"]: i for i, u in enumerate(units)}
    # air must be id 0
    blocks.sort(key=lambda b: (b["type"] != "Air",))
    blocks.insert(0, {"field": "air", "name": "air", "type": "Air", "vals": {}, "reqs": [],
                      "category": None, "consumes": [], "ammo": []})
    blocks = [b for i, b in enumerate(blocks) if not (i > 0 and b["name"] == "air")]
    block_ids = {b["name"]: i for i, b in enumerate(blocks)}

    os.makedirs(args.gen, exist_ok=True)
    sprites = Sprites(up)
    if not args.skip_sprites:
        assign_sprites(up, sprites, blocks, items, units)
    default_waves_cache = default_waves(up, {u["name"]: i for i, u in enumerate(units)})
    write_content(args.gen, blocks, items, units, sectors, sprites, block_ids, item_ids, unit_ids, liquids, statuses, tech)

    os.makedirs(os.path.join(args.romfs, "maps"), exist_ok=True)
    report = {}
    for s in SECTORS:
        report[s] = write_map(os.path.join(args.romfs, "maps", s + ".m3d"), maps[s], block_ids,
                              item_ids, unit_ids, blocks, default_waves(up, unit_ids))
    write_lang(up, args.romfs, blocks, items, units)
    if not args.skip_sprites:
        sprites.write(args.gfx)
        write_ui_header(args.gen, sprites)
        with open(os.path.join(args.gen, "sprites_gen.hpp"), "w") as f:
            f.write("// generated by tools/build_assets.py\n#pragma once\n")
            f.write("#define MDT_SHEET_COUNT %d\n" % sprites.sheet_count)
            f.write("static const unsigned short kSpriteRefs[][4] = {\n")
            for i, (s, local) in enumerate(sprites.refs):
                img = sprites.images[i]
                f.write("  {%d, %d, %d, %d}, // %s\n" % (s, local, img.width, img.height, sprites.names[i]))
            f.write("};\n")
            f.write("#define MDT_SPRITE_COUNT %d\n" % len(sprites.refs))
            f.write("enum SpriteName : short {\n")
            for i, nm in enumerate(sprites.names):
                f.write("  SPR_%s = %d,\n" % (ident(nm), i))
            f.write("};\n")
    with open(os.path.join(args.gen, "assets_report.json"), "w") as f:
        json.dump(report, f, indent=1, sort_keys=True)
    print("blocks=%d items=%d units=%d sprites=%d sectors=%d" %
          (len(blocks), len(items), len(units), len(sprites.names), len(SECTORS)))


# --------------------------------------------------------------------------
def assign_sprites(up, sp, blocks, items, units):
    sp.add("error", required=False)
    for it in items:
        it["spr"] = sp.add("item-" + it["name"])
        it["spr_world"] = sp.add_derived("world-item-" + it["name"], "item-" + it["name"], lambda im: im)
    for b in blocks:
        n, t = b["name"], b["type"]
        b["spr"] = b["spr_top"] = b["spr_rot"] = b["spr_team"] = b["spr_var"] = b["spr_extra"] = -1
        b["variants"] = 0
        if t == "Air":
            continue
        if t in ("Floor", "Ore", "Overlay", "StaticWall", "Prop"):
            if n == "spawn":
                continue
            v = up.variants(n)
            if v:
                b["variants"] = v
                b["spr_var"] = sp.add(n + "1")
                for i in range(2, v + 1):
                    sp.add(n + str(i))
            else:
                b["spr"] = sp.add(n, required=False)
            if t == "StaticWall" and up.sprite(n + "-shadow"):
                b["spr_extra"] = sp.add(n + "-shadow")
            continue
        if t == "Conveyor":
            b["spr_var"] = sp.add(n + "-0-0")
            for blend in range(5):
                for frame in range(4):
                    if blend or frame:
                        sp.add("%s-%d-%d" % (n, blend, frame))
            # Autotiler.sliced(): topHalf = left half of the region, botHalf = right half.
            # spr_extra + frame*2 = top half, + frame*2 + 1 = bottom half (Conveyor.draw joints)
            for frame in range(4):
                src = "%s-0-%d" % (n, frame)
                k = sp.add_derived(src + "-tophalf", src, lambda im: im.crop((0, 0, im.width // 2, im.height)))
                if frame == 0:
                    b["spr_extra"] = k
                sp.add_derived(src + "-bothalf", src, lambda im: im.crop((im.width // 2, 0, im.width, im.height)))
            continue
        if t == "Reconstructor":  # Reconstructor: region, in (input sides), out (rotation), payload, top
            size = b["vals"]["size"]
            b["spr"] = sp.add(n)
            b["spr_extra"] = sp.add("factory-in-%d" % size)
            b["spr_rot"] = sp.add("factory-out-%d" % size)
            b["spr_top"] = sp.add(n + "-top")
            continue
        if t == "UnitFactory":
            b["spr"] = sp.add(n)
            b["spr_rot"] = sp.add("factory-out-%d" % b["vals"]["size"])
            b["spr_top"] = sp.add("factory-top-%d" % b["vals"]["size"])
            continue
        if t == "StackConveyor":
            # StackConveyor: regions[state] (@-0..2), edge, stack; sliced(regions[0]) for the end joints
            b["spr_var"] = sp.add(n + "-0")
            sp.add(n + "-1"); sp.add(n + "-2")
            b["spr_top"] = sp.add(n + "-edge")
            b["spr_rot"] = sp.add(n + "-stack")
            src = n + "-0"
            b["spr_extra"] = sp.add_derived(src + "-tophalf", src, lambda im: im.crop((0, 0, im.width // 2, im.height)))
            sp.add_derived(src + "-bothalf", src, lambda im: im.crop((im.width // 2, 0, im.width, im.height)))
            b["spr"] = sp.add(n)
            continue
        if t == "Conduit":
            # Conduit.drawAt: bottom (Draw.color(botColor 565656), multiplied), liquid, top; 5 blend variants
            bot = n if up.sprite(n + "-bottom-0") else "conduit"  # @Load(fallback = "conduit-bottom-#")
            b["spr_var"] = sp.add_derived(bot + "-bottom-0-tinted", bot + "-bottom-0", lambda im: tint_image(im, 0x565656))
            for i in range(1, 5):
                sp.add_derived("%s-bottom-%d-tinted" % (bot, i), "%s-bottom-%d" % (bot, i), lambda im: tint_image(im, 0x565656))
            for i in range(5):
                sp.add("%s-top-%d" % (n, i))  # spr_var + 5 + i
            continue
        if t == "LiquidBridge":  # ItemBridge drawing: region, end, bridge
            b["spr"] = sp.add(n)
            b["spr_top"] = sp.add(n + "-end")
            b["spr_rot"] = sp.add(n + "-bridge")
            continue
        if t == "Reactor":  # NuclearReactor: region, top (coolant), lights (heat)
            b["spr"] = sp.add(n)
            b["spr_top"] = sp.add(n + "-top", required=False)
            b["spr_extra"] = sp.add(n + "-lights", required=False)
            continue
        if t == "Diode":  # PowerDiode.draw: region + arrow
            b["spr"] = sp.add(n)
            b["spr_top"] = sp.add(n + "-arrow", required=False)
            continue
        if t == "Unloader":  # Unloader.draw: region + center tinted with the sort item colour
            b["spr"] = sp.add(n)
            b["spr_top"] = sp.add(n + "-center")
            continue
        if t == "LiquidRouter":  # LiquidRouter.draw: bottom, liquid tiles, region
            b["spr"] = sp.add(n)
            b["spr_var"] = sp.add(n + "-bottom")
            continue
        if t == "Pump":  # DrawMulti(DrawDefault, DrawPumpLiquid)
            b["spr"] = sp.add(n)
            b["spr_top"] = sp.add(n + "-liquid")
            continue
        if t in TURRETS:
            size = b["vals"].get("size", 1)
            b["spr"] = sp.add("block-%d" % size)
            # DrawTurret: region + RegionParts; the official "-preview" sprite is that composition
            top = n + "-preview" if up.sprite(n + "-preview") else n
            b["spr_top"] = sp.add(top, outline=True, alias=n + "-turret")
            if t == "TractorBeam":  # TractorBeamTurret: laser / laser-end regions
                b["spr_rot"] = sp.add(n + "-laser", required=False)
                sp.add(n + "-laser-end", required=False)
            continue
        if t in ("MendProjector", "OverdriveProjector", "ForceProjector"):
            b["spr"] = sp.add(n)
            b["spr_top"] = sp.add(n + "-top", required=False)
            if t == "ForceProjector" and up.sprite(n + "-team"):  # teamRegion, multiplied by the team colour
                b["spr_team"] = sp.add_derived(n + "-team-derelict", n + "-team", lambda im: tint_image(im, 0x4d4e58))
                sp.add_derived(n + "-team-sharded", n + "-team", lambda im: tint_image(im, 0xffd37f))
                sp.add_derived(n + "-team-crux", n + "-team", lambda im: tint_image(im, 0xf25555))
            continue
        if t == "Wall" and up.variants(n):
            b["variants"] = up.variants(n)
            b["spr_var"] = sp.add(n + "1")
            for i in range(2, b["variants"] + 1):
                sp.add(n + str(i))
            continue
        b["spr"] = sp.add(n)
        if t == "Drill":
            b["spr_rot"] = sp.add(n + "-rotator")
            b["spr_top"] = sp.add(n + "-top")
        elif t in ("Crafter", "ConsumeGen", "Separator", "Reactor") and b.get("drawers"):
            b["layers"] = drawer_layers(up, sp, b)
        elif t == "Crafter" and b.get("draw_regions"):
            # DrawRegion layers: "-rotator" spins (spinSprite), the others are always drawn
            for suf in b["draw_regions"]:
                if suf == "-rotator":
                    b["spr_rot"] = sp.add(n + suf)
                else:
                    b["spr_extra"] = sp.add(n + suf)
        elif t == "ConsumeGen" and b.get("draw_regions"):
            # steam generator: DrawWarmupRegion(-top), DrawRegion(-turbine) x2, DrawRegion(-cap), DrawLiquidRegion(-liquid)
            if up.sprite(n + "-top"):
                b["spr_top"] = sp.add(n + "-top")
            for suf in b["draw_regions"]:
                if suf == "-turbine":
                    b["spr_rot"] = sp.add(n + suf)
                elif suf == "-cap":
                    b["spr_extra"] = sp.add(n + suf)
            if up.sprite(n + "-liquid"):
                b["spr_var"] = sp.add(n + "-liquid")
        elif t in ("Crafter", "ConsumeGen", "Battery") and up.sprite(n + "-top"):
            b["spr_top"] = sp.add(n + "-top")  # DrawFlame / DrawWarmupRegion / battery charge
        elif t == "Core":
            # team regions are masks multiplied by the team colour (Draw.color): derelict, sharded, crux
            b["spr_team"] = sp.add_derived(n + "-team-derelict", n + "-team", lambda im: tint_image(im, 0x4d4e58))
            sp.add_derived(n + "-team-sharded", n + "-team", lambda im: tint_image(im, 0xffd37f))
            sp.add_derived(n + "-team-crux", n + "-team", lambda im: tint_image(im, 0xf25555))
        elif t == "Bridge":
            b["spr_top"] = sp.add(n + "-end")
            b["spr_rot"] = sp.add(n + "-bridge")
            b["spr_extra"] = sp.add(n + "-arrow", required=False)
    for b in blocks:
        b["spr_icon"] = -1
        if b["type"] in ("Air", "Floor", "Ore", "Overlay", "StaticWall", "Prop"):
            continue
        layers = icon_layers(up, b)
        if layers:
            b["spr_icon"] = sp.add_icon(b["name"], layers, int(b["vals"].get("size", 1) or 1))
    for u in units:
        n = u["name"]
        u["spr"] = sp.add(n, outline=True)
        u["spr_cell"] = sp.add(n + "-cell", required=False)
        u["spr_base"] = sp.add(n + "-base", required=False)
        u["spr_leg"] = sp.add(n + "-leg", outline=True, required=False)
        w = u["weapon"]
        u["spr_weapon"] = sp.add(w["sprite"], outline=True, required=False) if w and w.get("sprite") else -1
    for extra in ("bullet", "bullet-back", "shell", "shell-back", "circle-shadow", "laser", "laser-end",
                  "minelaser", "minelaser-end", "drill-item-2", "power-node-laser", "laser-end",
                  "white", "shape-3"):
        sp.add(extra, required=False)
    for k in range(0, 40, 5):  # FireComp.regions: 40 frames, every fifth kept for the atlas
        sp.add("fire%d" % k)
    sp.add("logo")
    # solid white texel in each sheet: the 3DS backend draws rect() and line() with it, because
    # citro2d flushes its batch every time it alternates between untextured and textured quads
    sp.add_image("world-solid", Image.new("RGBA", (4, 4), (255, 255, 255, 255)))
    sp.add_image("nine-solid", Image.new("RGBA", (4, 4), (255, 255, 255, 255)))
    add_ui(up, sp)


SHARDED = 0xffd37f  # Team.sharded.color

# ---------------------------------------------------------------- Mindustry UI (lot "DA")
FONT_SIZES = [8, 10, 12, 14, 18, 24]
UI_ICONS = ["hammer", "pick", "copy", "right", "ok", "cancel", "rotate", "paste", "book-open", "trash", "units", "info-circle", "pause", "map"]   # pixel heights of core/assets/fonts/font.woff rendered into the atlas
NINE_PATCHES = ["button", "button-over", "button-down", "button-select", "button-red", "pane", "pane-2",
                "underline", "underline-white", "underline-disabled", "sideline", "inventory", "wavepane",
                "bar", "bar-top", "flat-down-base", "button-trans", "white-pane", "window-empty"]


def ui_charset(up):
    """Codepoints to rasterise: ASCII, every character of the non-CJK bundles used and of the UI strings."""
    chars = set(chr(c) for c in range(32, 127))
    root = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
    for fn in ("bundle.properties", "bundle_fr.properties", "bundle_de.properties", "bundle_es.properties", "bundle_it.properties"):
        for k, v in read_bundle(os.path.join(up.root, "core", "assets", "bundles", fn)).items():
            if k.startswith(("block.", "item.", "unit.", "liquid.", "sector.", "stat.", "category.", "wave", "schematic", "database")):
                chars |= set(v)
    try:
        chars |= set(open(os.path.join(root, "source", "app.cpp"), encoding="utf-8").read())
    except OSError:
        pass
    chars |= set("…’‘“”«»–—•°×€")
    return sorted(c for c in chars if ord(c) >= 32 and ord(c) < 0x3000 and c not in "\n\r\t")


def add_ui(up, sp):
    """Mindustry's own font and 9-patch UI drawables (Tex / Styles), at their native pixel size."""
    from PIL import ImageFont, ImageDraw
    path = os.path.join(up.root, "core", "assets", "fonts", "font.woff")
    charset = ui_charset(up)
    sp.font = []
    for size in FONT_SIZES:
        font = ImageFont.truetype(path, size)
        ascent, descent = font.getmetrics()
        glyphs = []
        for ch in charset:
            if not font.getmask(ch).getbbox() and ch != " ":
                if font.getlength(ch) <= 0:
                    continue
            bbox = font.getbbox(ch)
            adv = font.getlength(ch)
            if ch == " " or bbox[2] <= bbox[0] or bbox[3] <= bbox[1]:
                glyphs.append((ord(ch), -1, 0, 0, 0, 0, adv))
                continue
            w, h = bbox[2] - bbox[0], bbox[3] - bbox[1]
            im = Image.new("RGBA", (w, h), (255, 255, 255, 0))
            mask = Image.new("L", (w, h), 0)
            ImageDraw.Draw(mask).text((-bbox[0], -bbox[1]), ch, font=font, fill=255)
            im.putalpha(mask)
            sid = sp.add_image("glyph-%d-%04x" % (size, ord(ch)), im)
            glyphs.append((ord(ch), sid, bbox[0], bbox[1], w, h, adv))
        sp.font.append((size, ascent, descent, glyphs))
    # Icon (core/assets-raw/fontgen/config.json -> icon.ttf), white, recoloured when drawn
    import json
    cfg = json.load(open(os.path.join(up.root, "core", "assets-raw", "fontgen", "config.json")))
    codes = {g["css"]: g["code"] for g in cfg["glyphs"]}
    ifont = ImageFont.truetype(os.path.join(up.root, "core", "assets", "fonts", "icon.ttf"), 18)
    sp.icons = []
    for name in UI_ICONS:
        ch = chr(codes[name])
        bbox = ifont.getbbox(ch)
        w, h = max(1, bbox[2] - bbox[0]), max(1, bbox[3] - bbox[1])
        mask = Image.new("L", (w, h), 0)
        ImageDraw.Draw(mask).text((-bbox[0], -bbox[1]), ch, font=ifont, fill=255)
        im = Image.new("RGBA", (w, h), (255, 255, 255, 0))
        im.putalpha(mask)
        sp.icons.append((name, sp.add_image("icon-" + name, im)))
    sp.nine = []
    for n in NINE_PATCHES:
        p = os.path.join(up.sprites, "ui", n + ".9.png")
        if not os.path.exists(p):
            continue
        im = Image.open(p).convert("RGBA")
        W, H = im.size
        px = im.load()
        xs = [x for x in range(1, W - 1) if px[x, 0][3] > 128]   # Android-style stretch guides
        ys = [y for y in range(1, H - 1) if px[0, y][3] > 128]
        body = im.crop((1, 1, W - 1, H - 1))
        l, r = (xs[0] - 1, W - 1 - xs[-1] - 1) if xs else (body.width // 3, body.width // 3)
        t, b = (ys[0] - 1, H - 1 - ys[-1] - 1) if ys else (body.height // 3, body.height // 3)
        bw, bh = body.size
        cols = [(0, l), (l, bw - r), (bw - r, bw)]
        rows = [(0, t), (t, bh - b), (bh - b, bh)]
        first = -1
        for j, (y0, y1) in enumerate(rows):
            for i, (x0, x1) in enumerate(cols):
                # half of the desktop pixel size, like the world sprites (16 px per tile instead of 32)
                piece = downscale(body.crop((x0, y0, max(x1, x0 + 1), max(y1, y0 + 1))), 2)
                sid = sp.add_image("nine-%s-%d" % (n, j * 3 + i), piece)
                if first < 0:
                    first = sid
        sp.nine.append((n, first, (l + 1) // 2, (r + 1) // 2, (t + 1) // 2, (b + 1) // 2))


def write_ui_header(gen, sp):
    out = ["// generated by tools/build_assets.py: Mindustry font.woff glyphs and 9-patch drawables", "#pragma once",
           "#include <cstdint>", "namespace mdt { namespace ui {",
           "struct Glyph { uint16_t cp; int16_t spr; int8_t x, y; uint8_t w, h; float adv; };",
           "struct FontSize { int px, ascent, descent; const Glyph* glyphs; int count; };"]
    for size, asc, desc, glyphs in sp.font:
        out.append("static const Glyph kGlyphs%d[] = {%s};" % (size, ", ".join(
            "{%d, %d, %d, %d, %d, %d, %sf}" % (cp, sid, x, y, w, h, repr(float(adv))) for cp, sid, x, y, w, h, adv in glyphs)))
    out.append("static const FontSize kFont[] = {%s};" % ", ".join(
        "{%d, %d, %d, kGlyphs%d, %d}" % (size, asc, desc, size, len(g)) for size, asc, desc, g in sp.font))
    out.append("constexpr int kFontCount = %d;" % len(sp.font))
    out.append("enum Nine : int { %s, NINE_COUNT };" % ", ".join("NINE_" + ident(n).upper() for n, *_ in sp.nine))
    out.append("struct NinePatch { int16_t spr; uint8_t l, r, t, b; };  // spr..spr+8: TL T TR L C R BL B BR")
    out.append("static const NinePatch kNine[] = {%s};" % ", ".join(
        "{%d, %d, %d, %d, %d}" % (first, l, r, t, b) for n, first, l, r, t, b in sp.nine))
    out.append("enum IconSpr : int { %s };" % ", ".join("ICON_%s = %d" % (ident(n).upper(), sid) for n, sid in sp.icons))
    out.append("} }")
    open(os.path.join(gen, "ui_gen.hpp"), "w").write("\n".join(out) + "\n")

# layer kinds understood by App::drawBlock
LAYER_STATIC, LAYER_SPIN, LAYER_WARMUP, LAYER_LIQUID, LAYER_SPIN_REV, LAYER_LIQUID_TILE = 0, 1, 2, 3, 4, 5


def drawer_layers(up, sp, b):
    """DrawMulti(...) of the block, in drawing order, as (sprite, kind) layers."""
    n = b["name"]
    out = []
    for dr in b.get("drawers", []):
        m = re.match(r"new (\w+)\((.*?)\)(\{\{(.*)\}\})?$", dr.strip(), re.S)
        if not m:
            continue
        cls, args, body = m.group(1), m.group(2), m.group(4) or ""
        if cls == "DrawDefault":
            out.append((sp.add(n), LAYER_STATIC))
        elif cls == "DrawRegion":
            suf = re.match(r'\s*"([^"]*)"', args)
            suf = suf.group(1) if suf else ""
            if not up.sprite(n + suf):
                continue
            spin = "rotateSpeed" in body or "spinSprite" in body
            rev = re.search(r"rotateSpeed\s*=\s*-", body) is not None
            out.append((sp.add(n + suf), (LAYER_SPIN_REV if rev else LAYER_SPIN) if spin else LAYER_STATIC))
        elif cls in ("DrawWarmupRegion", "DrawFlame", "DrawGlowRegion", "DrawHeatRegion"):
            if up.sprite(n + "-top"):
                out.append((sp.add(n + "-top"), LAYER_WARMUP))
        elif cls == "DrawLiquidRegion":
            if up.sprite(n + "-liquid"):
                out.append((sp.add(n + "-liquid"), LAYER_LIQUID))
        elif cls == "DrawLiquidTile":
            out.append((-1, LAYER_LIQUID_TILE))
    return out


def compose_icon(up, layers, size):
    """Full-resolution composite of Block.icons() layers (tools/Generators.java)."""
    canvas = Image.new("RGBA", (32 * size, 32 * size))
    for name, outline, tint in layers:
        path = up.sprite(name)
        if not path:
            continue
        im = Image.open(path).convert("RGBA")
        if outline:
            im = add_outline(im, (0x40, 0x40, 0x49, 255), 3)
        if tint is not None:
            im = tint_image(im, tint)
        canvas.alpha_composite(im, ((canvas.width - im.width) // 2, (canvas.height - im.height) // 2))
    return canvas


def icon_layers(up, b):
    """Block.icons() of the upstream classes, as (sprite, outline, tint) layers."""
    n, t = b["name"], b["type"]
    size = int(b["vals"].get("size", 1) or 1)
    if t == "Reconstructor":
        return [(n, False, None), ("factory-in-%d" % size, False, None), ("factory-out-%d" % size, False, None), (n + "-top", False, None)]
    if t == "UnitFactory":
        return [(n, False, None), ("factory-out-%d" % size, False, None), ("factory-top-%d" % size, False, None)]
    if t == "Drill":                        # Drill.icons(): region, rotator, top
        return [(n, False, None), (n + "-rotator", False, None), (n + "-top", False, None)]
    if t in TURRETS:                        # DrawTurret.icons(): base, preview, (top)
        top = n + "-preview" if up.sprite(n + "-preview") else n
        layers = [("block-%d" % size, False, None), (top, True, None)]
        if up.sprite(n + "-top"):
            layers.append((n + "-top", False, None))
        return layers
    if t == "Conduit":                      # Conduit.icons(): conduit-bottom, topRegions[0]
        return [("conduit-bottom", False, 0x565656), (n + "-top-0", False, None)]
    if t == "Unloader":
        return [(n, False, None), (n + "-center", False, None)]
    if t == "LiquidRouter":                 # LiquidRouter.icons(): bottomRegion, region
        return [(n + "-bottom", False, None), (n, False, None)]
    if t == "Conveyor":                     # Conveyor.icons(): regions[0][0]
        return [(n + "-0-0", False, None)]
    if t == "Wall":                         # Wall.icons(): name or name + "1"
        return [(n if up.sprite(n) else n + "1", False, None)]
    if t == "ForceProjector":               # region + team region (sharded)
        return [(n, False, None), (n + "-team", False, SHARDED)]
    if t == "Core":                         # Generators: shard team top drawn over the region
        return [(n, False, None), (n + "-team", False, SHARDED)]
    if t == "Battery":                      # DrawMulti(DrawDefault, DrawPower, DrawRegion("-top"))
        return [(n, False, None), (n + "-top", False, None)]
    if b.get("drawers"):                    # DrawMulti.icons(): each drawer's icons, in drawer order
        layers = []
        for dr in b["drawers"]:
            m = re.match(r"new (\w+)\((.*?)\)", dr.strip(), re.S)
            if not m:
                continue
            if m.group(1) == "DrawDefault":
                layers.append((n, False, None))
            elif m.group(1) == "DrawRegion":
                suf = re.match(r'\s*"([^"]*)"', m.group(2))
                if suf and up.sprite(n + suf.group(1)):
                    layers.append((n + suf.group(1), False, None))
            # DrawLiquidTile / DrawLiquidRegion / DrawWarmupRegion / DrawFlame: no icon layer
        if layers:
            return layers
    if b.get("draw_regions"):               # DrawMulti icons: DrawDefault + every DrawRegion
        return [(n, False, None)] + [(n + suf, False, None) for suf in b["draw_regions"]]
    return [(n, False, None)]               # DrawDefault / Block.icons(): region


# --------------------------------------------------------------------------
def write_content(gen, blocks, items, units, sectors, sp, block_ids, item_ids, unit_ids, liquids=(), statuses=(), tech=()):
    h = ["// generated by tools/build_assets.py from upstream/Mindustry - do not edit",
         "#pragma once", "#include \"content.hpp\"", "namespace mdt {"]
    h.append("enum ItemId : short { %s, ITEM_COUNT };" % ", ".join("I_" + ident(i["name"]) for i in items))
    h.append("enum BlockId : short { %s, BLOCK_COUNT };" % ", ".join("B_" + ident(b["name"]) for b in blocks))
    h.append("enum UnitId : short { %s, UNIT_COUNT };" % ", ".join("U_" + ident(u["name"]) for u in units))
    h.append("enum SectorId : short { %s, SECTOR_COUNT };" % ", ".join("S_" + ident(s["name"]) for s in sectors))
    h.append("enum LiquidId : short { %s, LIQUID_COUNT };" % ", ".join("L_" + ident(l["name"]) for l in liquids))
    h.append("constexpr int TECH_COUNT = %d;" % len(tech))
    h.append("enum StatusId : short { %s, STATUS_COUNT };" % ", ".join("ST_" + ident(st["field"]) for st in statuses))
    legacy = open(os.path.join(os.path.dirname(os.path.abspath(__file__)), "legacy_blocks_v1.txt")).read().split()
    h.append("// block names of save format 1 (Mindustry 3DS 0.2), in their saved id order")
    h.append("constexpr int LEGACY_V1_BLOCK_COUNT = %d;" % len(legacy))
    h.append("extern const char* const kLegacyV1Blocks[LEGACY_V1_BLOCK_COUNT];")
    h.append("}")
    open(os.path.join(gen, "content_gen.hpp"), "w").write("\n".join(h) + "\n")

    c = ["// generated by tools/build_assets.py from upstream/Mindustry - do not edit",
         "#include \"content_gen.hpp\"", "namespace mdt {"]
    c.append("const ItemDef kItems[ITEM_COUNT] = {")
    for it in items:
        c.append('  {"%s", 0x%06x, %s, %d, %s, %s, %s, %d, %d, %d}, ' % (
            it["name"], it["color"], cfloat(it.get("cost", 1)), int(it.get("hardness", 0)),
            cfloat(it.get("flammability", 0)), cfloat(it.get("explosiveness", 0)),
            cfloat(it.get("healthScaling", 0)), 1 if it.get("buildable", True) else 0, it.get("spr", -1), it.get("spr_world", -1)))
    c.append("};")

    st_ids = {st["field"]: i for i, st in enumerate(statuses)}
    KINDS = {"BasicBulletType": 0, "FlakBulletType": 1, "ArtilleryBulletType": 2, "LaserBulletType": 3,
             "LightningBulletType": 4, "BulletType": 5, "MissileBulletType": 0, "BombBulletType": 7}

    def bullet(bl):
        if not bl:
            return "{}"
        def bn(k, d):
            x = bl.get(k, d)
            return x if isinstance(x, (int, float)) and not isinstance(x, bool) else d
        def bf(k, d):
            x = bl.get(k, d)
            return 1 if x is True else 0 if x is False else (1 if d else 0)
        lt = bl.get("__lightning") or {}
        sname = status_name(bl.get("status"))
        return ("{%s, %s, %s, %s, %s, %s, %s, %s, %s, %d, %d, %d, "
                "%d, %s, %d, %d, %d, %d, %d, %s, %s, %s, %s, %d, %d, %s, %d, %d, %d, %s, %s, %d, %s, %s}") % (
            cfloat(bl.get("speed")), cfloat(bl.get("damage")), cfloat(bl.get("lifetime")),
            cfloat(bl.get("ammoMultiplier", 2)), cfloat(bl.get("reloadMultiplier", 1)),
            cfloat(bl.get("splashDamage", 0)), cfloat(bl.get("splashDamageRadius", 0)),
            cfloat(bl.get("buildingDamageMultiplier", 1)), cfloat(bl.get("homingPower", 0)),
            1 if bl.get("collidesAir", True) else 0, 1 if bl.get("collidesGround", True) else 0,
            KINDS.get(bl.get("__class"), 0),
            st_ids.get(sname, -1), cfloat(bn("statusDuration", 480)), bf("pierce", False), int(bn("pierceCap", -1)),
            bf("pierceBuilding", False), bf("makeFire", False), int(bn("incendAmount", 0)), cfloat(bn("incendChance", 1)),
            cfloat(bn("incendSpread", 8)), cfloat(bn("hitSize", 4)), cfloat(bn("length", 160)),
            int(bn("lightning", 0)), int(bn("lightningLength", 5)), cfloat(bn("lightningDamage", -1)),
            bf("hittable", True), bf("reflectable", True), bf("absorbable", True),
            cfloat(bn("width", 5)), cfloat(bn("height", 7)),
            st_ids.get(status_name(lt.get("status")), -1), cfloat(lt.get("statusDuration", 10) if lt else 10),
            cfloat(lt.get("buildingDamageMultiplier", 1) if lt else 1))

    c.append("const BlockDef kBlocks[BLOCK_COUNT] = {")
    for b in blocks:
        v = b["vals"]
        size = int(v.get("size", 1) or 1)
        reqs = b["reqs"]
        health = v.get("health", -1)
        if isinstance(health, str) or health is None:
            health = -1
        if health == -1:  # Block.init(): scaledHealth default 40 * (1 + sum(healthScaling))
            scaled = v.get("scaledHealth", -1)
            if not isinstance(scaled, (int, float)) or scaled < 0:
                scaling = 1.0 + sum(items[item_ids[it]].get("healthScaling", 0) for it, _ in reqs)
                health = round(size * size * 40 * scaling / 5) * 5
            else:
                health = int(size * size * scaled)
        build_cost = 20.0
        if reqs:  # Block.init(): buildCost = sum(amount * item.cost) * buildCostMultiplier
            build_cost = sum(a * items[item_ids[it]].get("cost", 1) for it, a in reqs)
        bcm = v.get("buildCostMultiplier", 1)
        build_cost *= bcm if isinstance(bcm, (int, float)) else 1
        cat = b.get("category")
        cat_i = CATEGORIES.index(cat) if cat in CATEGORIES else -1
        buildable = 1 if (cat is not None and b.get("visibility") not in ("editorOnly", "sandboxOnly", "hidden")) else 0
        req_s = ", ".join("{%d, %d}" % (item_ids[it], a) for it, a in reqs[:4])
        cons_s = ", ".join("{%d, %d}" % (item_ids[it], a) for it, a in b["consumes"][:3])
        out = b.get("output")
        shoot = b.get("shoot", {})
        ammo_s = ", ".join("{%d, %s}" % (item_ids[it] if it else -1, bullet(bl)) for it, bl in b["ammo"][:3])
        drop = b.get("item_drop")
        def num(k, d=0):
            x = v.get(k, d)
            return x if isinstance(x, (int, float)) and not isinstance(x, bool) else d
        def flag(k, d=False):
            x = v.get(k, d)
            return 1 if x is True else 0
        is_deep = 1 if num("drownTime") > 0 else 0
        c.append(("  {\"%s\", BType::%s, %d, %d, %d, %d, %d, %s, %s, %d, "
                  "{%s}, %d, {%s}, %d, {%d, %d}, %s, %s, %s, "
                  "%d, %d, %d, %d, %d, %d, %d, %d, %d, %d, %s, "
                  "%s, %s, %d, %s, %s, %s, %s, %s, %s, %d, "
                  "%s, %s, %s, %s, %s, %d, %d, %d, %d, {%s}, %d, %d, %d, %s, %d, %s, %s, %s, %s, %d, %d, %s, %s, %s},") % (
            b["name"], b["type"], cat_i, size, flag("solid"), flag("rotate"), buildable,
            cfloat(health), cfloat(build_cost), int(num("itemCapacity", 10)),
            req_s, len(reqs[:4]), cons_s, len(b["consumes"][:3]),
            item_ids[out[0]] if out else -1, out[1] if out else 0,
            cfloat(num("craftTime", 80)), cfloat(b.get("power_use", 0)), cfloat(b.get("power_buffer", 0)),
            b.get("spr", -1), b.get("spr_top", -1), b.get("spr_rot", -1), b.get("spr_team", -1),
            b.get("spr_var", -1), b.get("spr_extra", -1), b.get("variants", 0),
            item_ids.get(drop, -1) if drop else -1, flag("isLiquid"), is_deep, cfloat(num("speedMultiplier", 1)),
            cfloat(num("speed")), cfloat(num("displayedSpeed")), int(num("capacity", 0) or num("bufferCapacity", 0)),
            cfloat(num("range")), cfloat(num("drillTime", 300)), cfloat(num("hardnessDrillMultiplier", 50)),
            cfloat(num("warmupSpeed", 0.015)), cfloat(num("powerProduction")), cfloat(num("itemDuration", 120)),
            int(num("maxNodes", 3)),
            cfloat(num("laserRange", 6)), cfloat(num("reload", 10)), cfloat(num("rotateSpeed", 5)),
            cfloat(num("inaccuracy")), cfloat(num("shootCone", 8)), int(num("maxAmmo", 30)),
            int(shoot.get("shots", 1)), 1 if v.get("targetAir", True) is not False else 0,
            1 if v.get("targetGround", True) is not False else 0, ammo_s, len(b["ammo"][:3]),
            b.get("spr_icon", -1), 1 if b.get("square", True) else 0,
            liquid_cols(b, num, flag), VARIANT.get(b["field"], 0),
            cfloat(num("liquidBoostIntensity", 1.6) if b.get("boost") else 0),
            extra_cols(b, num), attr_cols(b, num), defense_cols(b, num, flag, st_ids),
            unit_ids.get(b.get("factory_unit"), -1), int(num("unitCapModifier")),
            plan_cols(b, unit_ids, item_ids), cfloat(num("constructTime", 0) if b["type"] == "Reconstructor" else 0),
            "0x%06x" % b.get("map_color", 0),
        ))
        b["tier"] = int(num("tier"))
    c.append("};")
    c.append("const unsigned char kBlockTier[BLOCK_COUNT] = {%s};" % ", ".join(str(b.get("tier", 0)) for b in blocks))

    c.append("const UnitDef kUnits[UNIT_COUNT] = {")
    for u in units:
        w = u["weapon"] or {}
        def un(k, d=0):
            x = u.get(k, d)
            return x if isinstance(x, (int, float)) and not isinstance(x, bool) else d
        bl = w.get("bullet")
        # UnitType.init(): range defaults to the max weapon bullet range (speed * lifetime)
        rng = un("range", -1)
        if rng < 0 and bl:
            rng = float(bl.get("speed", 1)) * float(bl.get("lifetime", 40))
        c.append("  {\"%s\", %s, %s, %s, %s, %s, %s, %d, %s, %d, %s, %d, %s, {%s, %s, %s, %d, %s}, %d, %d, %d, %d, %d, %s, %d, %d, %s, %s, %s}," % (
            u["name"], cfloat(un("speed", 1.1)), cfloat(un("health", 200)), cfloat(un("hitSize", 6)),
            cfloat(un("rotateSpeed", 5)), cfloat(un("drag", 0.3)), cfloat(un("accel", 0.5)),
            1 if u.get("flying") is True else 0, cfloat(un("mineSpeed", 1)), int(un("mineTier", -1)),
            cfloat(max(0, un("buildSpeed", -1))), int(un("itemCapacity", -1)), cfloat(rng),
            cfloat(w.get("reload", 1) if isinstance(w.get("reload"), (int, float)) else 1),
            cfloat(w.get("x", 0) if isinstance(w.get("x"), (int, float)) else 0),
            cfloat(w.get("y", 0) if isinstance(w.get("y"), (int, float)) else 0),
            1 if w.get("mirror", True) is not False else 0, bullet(bl),
            u.get("spr", -1), u.get("spr_cell", -1), u.get("spr_base", -1), u.get("spr_leg", -1),
            u.get("spr_weapon", -1), cfloat(un("engineOffset", 5)),
            u.get("ai", 0), u.get("target_flag", 0), cfloat(u["repair"][0]), cfloat(u["repair"][1]), cfloat(u["repair"][2])))
    c.append("};")
    st_ids = {st["field"]: i for i, st in enumerate(statuses)}
    c.append("const StatusDef kStatuses[STATUS_COUNT] = {")
    for st in statuses:
        mask = lambda names: sum(1 << st_ids[x] for x in names if x in st_ids)
        c.append('  {"%s", 0x%06x, %s, %s, %s, %s, %s, %s, %d, %d, 0x%x, 0x%x},' % (
            st["name"], st["color"], cfloat(st["damage"]), cfloat(st["speed"]), cfloat(st["health"]),
            cfloat(st["dmg"]), cfloat(st["reload"]), cfloat(st["transition"]), st["reactive"], st["permanent"],
            mask(st["opp"]), mask(st["aff"])))
    c.append("};")
    sec_ids = {s: i for i, s in enumerate(SECTORS)}
    dw = default_waves_cache
    c.append("const DefaultWave kDefaultWaves[] = {%s};" % ", ".join(
        "{%d, %d, %d, %d, %d, %d, %s, %s, %s}" % (unit_ids[g["type"]], int(g["begin"]), int(min(g["end"], 2147483647)),
            max(1, int(g["spacing"])), int(g["amount"]), int(g["max"]), cfloat(float(min(g["scaling"], 2147483647))),
            cfloat(float(g["shields"])), cfloat(float(g["shieldScaling"]))) for g in dw))
    c.append("const int kDefaultWaveCount = %d;" % len(dw))
    c.append("const TechDef kTech[TECH_COUNT] = {")
    for e in tech:
        c.append("  {%d, %d, %d, {%s}, %d}," % (block_ids[e["block"]], e["parent"], sec_ids.get(e["sector"], -1),
                 ", ".join("{%d, %d}" % (item_ids[it], a) for it, a in e["cost"][:4]), len(e["cost"][:4])))
    c.append("};")
    c.append("const LiquidDef kLiquids[LIQUID_COUNT] = {")
    for l in liquids:
        c.append('  {"%s", 0x%06x, %s, %s, %s, %d},' % (l["name"], l["color"], cfloat(l["flammability"]), cfloat(l["temperature"]),
                                               cfloat(l["heatCapacity"]), 1 if l["coolant"] else 0))
    c.append("};")
    legacy = open(os.path.join(os.path.dirname(os.path.abspath(__file__)), "legacy_blocks_v1.txt")).read().split()
    c.append("const char* const kLegacyV1Blocks[LEGACY_V1_BLOCK_COUNT] = {%s};" % ", ".join('"%s"' % n for n in legacy))
    c.append("const SectorDef kSectors[SECTOR_COUNT] = {")
    for s in sectors:
        c.append('  {"%s", %d, %d, %s},' % (s["name"], int(s.get("captureWave", 0) or 0),
                                            int(s.get("difficulty", 0) or 0),
                                            cfloat(s.get("startWaveTimeMultiplier", 2) or 2)))
    c.append("};")
    c.append("}")
    open(os.path.join(gen, "content_gen.cpp"), "w").write("\n".join(c) + "\n")


def extra_cols(b, num):
    """outputLiquid, Separator results, NuclearReactor parameters, DrawMulti layers."""
    ids = b.get("liquid_ids", {})
    out = b.get("output_liquid")
    res = b.get("results", [])[:4]
    item_ids = b.get("item_ids", {})
    res_s = ", ".join("{%d, %d}" % (item_ids[it], a) for it, a in res)
    layers = b.get("layers", [])[:6]
    lay_s = ", ".join("{%d, %d}" % (sid, kind) for sid, kind in layers)
    return "%d, %s, {%s}, %d, %s, %s, %s, %s, {%s}, %d" % (
        ids.get(out[0], -1) if out else -1, cfloat(out[1] if out else 0), res_s, len(res),
        cfloat(num("heating", 0.01) if b["type"] == "Reactor" else 0), cfloat(num("coolantPower", 0.5) if b["type"] == "Reactor" else 0),
        cfloat(num("explosionRadius", 0)), cfloat(num("explosionDamage", 0)), lay_s, len(layers))


ATTRIBUTES = ["heat", "spores", "water", "oil"]


def plan_cols(b, unit_ids, item_ids):
    """UnitFactory.plans (unit, time, requirements) and Reconstructor.upgrades pairs."""
    plans = b.get("plans", [])
    ps = ", ".join("{%d, %s, {%s}, %d}" % (unit_ids[u], cfloat(t), ", ".join("{%d, %d}" % (item_ids[it], a) for it, a in req[:3]), len(req[:3]))
                   for u, t, req in plans)
    ups = b.get("upgrades", [])
    us = ", ".join("{%d, %d}" % (unit_ids[a], unit_ids[c]) for a, c in ups)
    return "{%s}, %d, {%s}, %d" % (ps, len(plans), us, len(ups))


def defense_cols(b, num, flag, st_ids):
    """Turret shoot pattern and coolant, wall reactions, projectors, point defense / tractor beam, floor status."""
    t = b["type"]
    shoot = b.get("shoot", {})
    coolant = b.get("coolant", 0.1 if t == "ForceProjector" else 0)  # ForceProjector: consumeCoolant(coolantConsumption)
    if t == "ForceProjector":
        coolant = num("coolantConsumption", 0.1)
    boost = b.get("boost_item")
    ids = b.get("item_ids", {})
    fs = status_name(b["vals"].get("status")) if t == "Floor" else None
    return ("%s, %s, %d, %s, %s, "
            "%s, %s, %s, %d, %d, %d, "
            "%s, %s, %s, %s, %s, %s, %d, "
            "%s, %s, %s, %s, %s, %s, %s, "
            "%s, %s, %s, %s, %d, %s") % (
        cfloat(shoot.get("shotDelay", 0)), cfloat(shoot.get("firstShotDelay", 0)),
        0 if b["vals"].get("consumeAmmoOnce") is False else 1, cfloat(coolant),
        cfloat(num("coolantMultiplier", 5)),
        cfloat(num("chanceDeflect", -1)), cfloat(num("lightningChance", -1)), cfloat(num("lightningDamage", 20)),
        int(num("lightningLength", 17)), flag("insulated"), flag("absorbLasers"),
        cfloat(num("healPercent", 12)), cfloat(num("phaseBoost", 12)), cfloat(num("phaseRangeBoost", 50 if t == "MendProjector" else 20)),
        cfloat(num("phaseUseTime", 350) if t == "ForceProjector" else num("useTime", 400)), cfloat(num("speedBoost", 1.5)), cfloat(num("speedBoostPhase", 0.75)),
        ids.get(boost, -1) if boost else -1,
        cfloat(num("radius", 101.7)), cfloat(num("shieldHealth", 700)), cfloat(num("cooldownNormal", 1.75)),
        cfloat(num("cooldownLiquid", 1.5)), cfloat(num("cooldownBrokenBase", 0.35)), cfloat(num("phaseRadiusBoost", 80)),
        cfloat(num("phaseShieldBoost", 400)),
        cfloat(num("bulletDamage", 10)), cfloat(num("force", 0.3)), cfloat(num("scaledForce", 0)),
        cfloat(num("damage", 0) if t == "TractorBeam" else 0),
        st_ids.get(fs, -1), cfloat(num("statusDuration", 60) if t == "Floor" else 0))


def attr_cols(b, num):
    """Floor attributes, AttributeCrafter attribute / baseEfficiency / boostScale / maxBoost."""
    attrs = b.get("attrs", {})
    a_s = ", ".join(cfloat(attrs.get(a, 0)) for a in ATTRIBUTES)
    attr = -1
    if b.get("class") == "AttributeCrafter":
        ref = b["vals"].get("attribute")
        name = getattr(ref, "field", None) or (ref.split(".")[-1] if isinstance(ref, str) else "heat")
        attr = ATTRIBUTES.index(name) if name in ATTRIBUTES else -1
    return "{%s}, %d, %s, %s, %s" % (a_s, attr, cfloat(num("baseEfficiency", 1)),
                                     cfloat(num("boostScale", 1)), cfloat(num("maxBoost", 1)))


def liquid_cols(b, num, flag):
    """Liquid fields of BlockDef: capacity, pumpAmount, consumeLiquid, floor liquidDrop..."""
    ids = b.get("liquid_ids", {})
    t = b["type"]
    has = t in ("Pump", "Conduit", "LiquidRouter", "LiquidBridge", "LiquidJunction") or "liquid_use" in b or bool(b.get("boost")) or "output_liquid" in b \
        or "coolant" in b or t == "ForceProjector"
    use = b.get("liquid_use") or b.get("boost")  # ConsumeLiquid, or the optional .boost() one
    drop = b.get("liquid_drop")
    # Block.liquidCapacity defaults to 10; LiquidRouter(20) / tank values come from the class/def
    cap = num("liquidCapacity", 10) if has else 0
    # LiquidBlock.outputsLiquid = true (Pump, Conduit, LiquidRouter)
    outputs = 1 if t in ("Pump", "Conduit", "LiquidRouter", "LiquidBridge", "LiquidJunction") or "output_liquid" in b else 0
    return "%s, %s, %d, %s, %d, %s, %d, %d, %d, %s" % (
        cfloat(cap), cfloat(num("pumpAmount", 0.2) if t == "Pump" else 0),
        ids.get(use[0], -1) if use else -1, cfloat(use[1] if use else 0),
        ids.get(drop, -1) if drop else -1, cfloat(num("liquidMultiplier", 1)),
        flag("floating"), outputs, 1 if has else 0, cfloat(num("liquidPressure", 1)))


# --------------------------------------------------------------------------
def write_map(path, m, block_ids, item_ids, unit_ids, blocks, fallback_waves):
    """M3D map: little endian, see source/mapio.cpp for the reader."""
    w, h = m.width, m.height
    btype = {b["name"]: b["type"] for b in blocks}
    dropped = {}

    def bid(name, kinds):
        i = block_ids.get(name)
        if i is None or btype[name] not in kinds:
            dropped[name] = dropped.get(name, 0) + 1
            return 0
        return i

    floors = [bid(n, ("Floor",)) or block_ids["stone"] for n in m.floor]
    ores = [bid(n, ("Ore", "Overlay")) if n != "air" else 0 for n in m.overlay]
    env = []
    for n in m.block:
        if n == "air" or btype.get(n) not in ("StaticWall", "Prop"):
            env.append(0)
        else:
            env.append(block_ids[n])
    builds = []
    for (x, y, name, team, rot) in m.buildings:
        if name in block_ids and btype[name] not in ("StaticWall", "Prop", "Floor", "Ore", "Overlay", "Air"):
            builds.append((x, y, block_ids[name], team, rot))
        else:
            dropped[name] = dropped.get(name, 0) + 1
    spawns = [(i % w, i // w) for i, n in enumerate(m.overlay) if n == "spawn"]
    rules = {}
    try:
        rules = parse_minjson(m.tags.get("rules", "{}"))
    except Exception as e:  # noqa: BLE001
        print("warning: rules of %s unreadable: %s" % (path, e))
    waves = []
    for g in rules.get("spawns", []) or []:
        t = g.get("type", "dagger")
        if t not in unit_ids:
            continue
        waves.append({"type": t, "begin": g.get("begin", 0), "end": g.get("end", 2147483647),
                      "spacing": g.get("spacing", 1), "scaling": g.get("scaling", 2147483647),
                      "amount": g.get("amount", 1), "max": g.get("max", 40),
                      "shields": g.get("shields", 0), "shieldScaling": g.get("shieldScaling", 0)})
    if not waves:
        waves = fallback_waves
    core_items = []
    loadout = rules.get("loadout") or []
    for st in loadout:
        if isinstance(st, dict) and st.get("item") in item_ids:
            core_items.append((item_ids[st["item"]], int(st.get("amount", 0))))
    wave_spacing = float(rules.get("waveSpacing", 7200))
    out = bytearray()
    out += b"M3DM" + struct.pack("<HHH", 1, w, h)
    name = m.tags.get("name", "map").encode()
    out += struct.pack("<H", len(name)) + name
    out += struct.pack("<fBB", wave_spacing, 1 if rules.get("waveTimer", True) else 0,
                       1 if rules.get("waves", True) else 0)
    for arr in (floors, ores, env):
        out += struct.pack("<%dH" % len(arr), *arr)
    out += struct.pack("<I", len(builds))
    for b in builds:
        out += struct.pack("<HHHBB", *b)
    out += struct.pack("<H", len(spawns))
    for s in spawns:
        out += struct.pack("<HH", *s)
    out += struct.pack("<H", len(core_items))
    for it in core_items:
        out += struct.pack("<hi", *it)
    out += struct.pack("<H", len(waves))
    for g in waves:
        out += struct.pack("<hiiiiifff", unit_ids[g["type"]], int(g["begin"]), int(min(g["end"], 2147483647)),
                           max(1, int(g["spacing"])), int(g["amount"]), int(g["max"]),
                           float(min(g["scaling"], 2147483647)), float(g["shields"]), float(g["shieldScaling"]))
    # MapObjectives (Ground Zero tutorial): appended section, read when present
    KIND = {"Item": 0, "BuildCount": 1, "CoreItem": 2, "Timer": 3, "DestroyUnits": 4, "Flag": 5}
    FLAGS = {"duoAmmo": 1, "scatterAmmo": 2}
    objs = [o for o in (rules.get("objectives") or []) if isinstance(o, dict)]
    out += struct.pack("<H", len(objs))
    for o in objs:
        kind = KIND.get(o.get("class"), 255)
        target = -1
        if kind == 1:
            target = block_ids.get(o.get("block"), -1)
        elif kind in (0, 2):
            target = item_ids.get(o.get("item", "copper"), -1)
        count = int(o.get("amount", o.get("count", 1)) or 1)
        dur = float(o.get("duration", 60 * 30))
        fl = (1 if "spawnWave" in (o.get("flagsAdded") or []) else 0) | (2 if "allowWaves" in (o.get("flagsAdded") or []) else 0)
        marker = ""
        for mk in o.get("markers") or []:
            if isinstance(mk, dict) and str(mk.get("text", "")).startswith("@"):
                marker = mk["text"][1:]
                break
        text = str(o.get("text", ""))[1:] if str(o.get("text", "")).startswith("@") else ""
        parents = [int(p) for p in (o.get("parents") or [])]
        out += struct.pack("<BhifBB", kind, target, count, dur, fl, FLAGS.get(o.get("flag"), 0))
        out += struct.pack("<B", len(parents)) + bytes(parents)
        for s_ in (marker, text):
            bs = s_.encode()
            out += struct.pack("<H", len(bs)) + bs
    with open(path, "wb") as f:
        f.write(out)
    return {"size": [w, h], "buildings": len(builds), "spawns": len(spawns), "waves": len(waves),
            "dropped": dropped, "waveSpacing": wave_spacing}


def read_bundle(path):
    out = {}
    if not os.path.exists(path):
        return out
    for line in open(path, encoding="utf-8"):
        line = line.rstrip("\n")
        if "=" in line and not line.lstrip().startswith("#"):
            k, v = line.split("=", 1)
            v = re.sub(r"\[[^\]]*\]", "", v.strip()).replace("\\n", "\n")
            # \uXXXX escapes: icon-font glyphs (private use area) are dropped, others decoded
            v = re.sub(r"\\u([0-9a-fA-F]{4})", lambda mm: "" if 0xE000 <= int(mm.group(1), 16) <= 0xF8FF else chr(int(mm.group(1), 16)), v)
            out[k.strip()] = re.sub(r"  +", " ", v).replace("\n ", "\n").strip()
    return out


def write_lang(up, romfs, blocks, items, units):
    os.makedirs(os.path.join(romfs, "lang"), exist_ok=True)
    keys = ["block.%s.name" % b["name"] for b in blocks if b["type"] != "Air"]
    keys += ["block.%s.description" % b["name"] for b in blocks if b.get("category")]
    keys += ["item.%s.name" % i["name"] for i in items]
    keys += ["item.%s.description" % i["name"] for i in items]
    keys += ["unit.%s.description" % u["name"] for u in units]
    keys += ["gz." + k for k in ("mine", "research", "conveyors", "drills", "lead", "moveup", "turrets", "duoammo",
             "walls", "defend", "aa", "scatterammo", "supplyturret", "zone1", "zone2", "zone3", "finish")]
    keys += ["objective.enemiesapproaching", "research", "objectives", "techtree", "research.load", "research.discard",
             "locked", "complete", "launch.text", "customgame", "newgame", "map.random", "mode.survival.name", "mode.sandbox.name"]
    keys += ["database", "back", "content.block.name", "content.item.name", "content.unit.name",
             "category.general", "category.power", "category.liquids", "category.items", "category.crafting",
             "category.function", "category.optional"]
    keys += ["stat." + k for k in ("health", "size", "buildtime", "buildcost", "input", "output", "poweruse",
             "basepowergeneration", "powercapacity", "range", "itemcapacity", "liquidcapacity", "productiontime",
             "ammo", "reload", "damage", "speed", "armor", "flammability", "explosiveness", "radioactivity",
             "charge", "hardness", "buildspeed", "minespeed", "minetier", "targetsair", "targetsground", "tiles")]
    keys += ["unit." + k for k in ("seconds", "persecond", "blocks", "powersecond", "itemssecond", "liquidsecond", "items", "minutes")]
    keys += ["unit.%s.name" % u["name"] for u in units]
    keys += ["liquid.%s.name" % n for n in ("water", "oil", "cryofluid", "slag")]
    keys += ["sector.%s.name" % s for s in SECTORS]
    keys += ["sector.%s.description" % s for s in SECTORS]
    keys += ["wave", "wave.waiting", "wave.waveInProgress", "quit", "ok", "back", "loading",
             "gameover", "sector.captured", "save.quit", "campaign", "play", "paused", "resume",
             "settings", "about.button", "objective.research", "launch.text", "unpause", "skipwave"]
    for code, fn in (("en", "bundle.properties"), ("fr", "bundle_fr.properties"),
                     ("es", "bundle_es.properties"), ("de", "bundle_de.properties"),
                     ("it", "bundle_it.properties"), ("ja", "bundle_ja.properties")):
        base = read_bundle(os.path.join(up.root, "core", "assets", "bundles", "bundle.properties"))
        loc = read_bundle(os.path.join(up.root, "core", "assets", "bundles", fn))
        with open(os.path.join(romfs, "lang", code + ".txt"), "w", encoding="utf-8") as f:
            for k in keys:
                # touch-screen variants of the tutorial texts (gz.*.mobile)
                v = loc.get(k + ".mobile") or loc.get(k) or base.get(k + ".mobile") or base.get(k)
                if v:
                    f.write("%s=%s\n" % (k, v.replace("\n", "\\n")))


if __name__ == "__main__":
    main()
