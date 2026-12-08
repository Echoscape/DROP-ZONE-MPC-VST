#!/usr/bin/env python3
"""make_skin.py - draws Drop Zone's laser-warehouse artwork and writes its MPC skin (skins/TUI.json, Q-Links.json, PNGs).

Run:  python3 "plugins/Drop Zone/tools/make_skin.py"
Parameter indices come from tools/params.json (host_sim dump), looked up by NAME. Regenerate it after
changing parameters:
    .sdk-tools/host_sim "plugins/Drop Zone/build/native/drop-zone.so" dump > "plugins/Drop Zone/tools/params.json"

Look: pitch-black warehouse, steel truss along the top, green and cyan laser fans cutting through haze,
LED dot-matrix logo, dark glass panels with neon brackets, LED-ring knobs and a 32-segment build meter
that fills up to the DROP lamp. All artwork is original and generated here.
"""
import json, math, os, random
from PIL import Image, ImageChops, ImageDraw, ImageFilter, ImageFont

HERE = os.path.dirname(os.path.abspath(__file__))
OUT = os.path.join(HERE, "..", "skins"); os.makedirs(OUT, exist_ok=True)
PARAMS = json.load(open(os.path.join(HERE, "params.json")))["params"]
IDX = {p["name"]: p["index"] for p in PARAMS}
def P(name): return "Parameter %d" % IDX[name]

GREEN = (57, 255, 20); CYAN = (0, 236, 255); MAG = (255, 36, 160); UV = (150, 70, 255); AMBER = (255, 190, 40)
WHITE = (255, 255, 255); INK = (3, 5, 6); DIM = (150, 205, 160)
PINK, VIOLET, LIME, YEL = GREEN, UV, GREEN, AMBER      # names the shared helpers use

def hx(c, a=255): return "%02x%02x%02x%02x" % (a, c[0], c[1], c[2])
def font(sz, kind="bold"):
    f = {"bold": "DejaVuSans-Bold.ttf", "mono": "DejaVuSansMono-Bold.ttf", "cond": "DejaVuSansCondensed-Bold.ttf"}[kind]
    return ImageFont.truetype("/usr/share/fonts/truetype/dejavu/" + f, sz)
SS = 3
def save(img, name): img.save(os.path.join(OUT, name), optimize=True); return name

# ================================================================ artwork
def add_glow(base, layer, blur=(10, 3)):
    """additive light: blurred glow passes + the sharp core"""
    rgb = base.convert("RGB")
    for r in blur:
        rgb = ImageChops.add(rgb, layer.filter(ImageFilter.GaussianBlur(r)).convert("RGB"))
    rgb = ImageChops.add(rgb, layer.convert("RGB"))
    return rgb.convert("RGBA")

def scene(W=1280, H=628, seed=3):
    rnd = random.Random(seed)
    img = Image.new("RGBA", (W, H)); d = ImageDraw.Draw(img)
    for y in range(H):
        t = y / H; c = (int(8 - 5 * t), int(11 - 6 * t), int(14 - 8 * t)); d.line([(0, y), (W, y)], fill=c + (255,))
    # haze
    hz = Image.new("RGB", (W, H)); hd = ImageDraw.Draw(hz)
    for _ in range(9):
        x, y, r = rnd.randrange(W), rnd.randrange(80, H), rnd.randrange(120, 300)
        col = rnd.choice([GREEN, CYAN, UV])
        hd.ellipse([x - r, y - r * 0.5, x + r, y + r * 0.5], fill=tuple(int(v * 0.07) for v in col))
    img = ImageChops.add(img.convert("RGB"), hz.filter(ImageFilter.GaussianBlur(60))).convert("RGBA")
    # LED floor dots
    d = ImageDraw.Draw(img)
    for y in range(392, H, 9):
        for x in range(4 + (y // 9) % 2 * 4, W, 9):
            d.point((x, y), fill=(20, 40, 24, 255))
    # laser fans from three emitters on the truss
    beams = Image.new("RGB", (W, H)); bd = ImageDraw.Draw(beams)
    emit = [(170, 30), (640, 30), (1110, 30)]
    for k, (ex, ey) in enumerate(emit):
        col = [GREEN, CYAN, GREEN][k]
        base = rnd.uniform(-0.4, 0.4)
        for j in range(9):
            a = math.pi / 2 + base + (j - 4) * rnd.uniform(0.09, 0.15)
            L = 1400
            x2, y2 = ex + math.cos(a) * L, ey + math.sin(a) * L
            v = rnd.uniform(0.35, 0.8)
            bd.line([(ex, ey), (x2, y2)], fill=tuple(int(c * v) for c in col), width=2)
    img = add_glow(img, beams, (8, 2))
    # truss
    d = ImageDraw.Draw(img)
    d.rectangle([0, 6, W, 10], fill=(48, 52, 58, 255)); d.rectangle([0, 34, W, 38], fill=(48, 52, 58, 255))
    for x in range(0, W + 28, 28):
        d.line([(x, 10), (x + 14, 34)], fill=(40, 44, 50, 255), width=2); d.line([(x + 14, 34), (x + 28, 10)], fill=(40, 44, 50, 255), width=2)
    for ex, ey in emit:
        d.rectangle([ex - 14, ey - 4, ex + 14, ey + 12], fill=(22, 24, 28, 255), outline=(70, 76, 84, 255))
        d.ellipse([ex - 4, ey + 2, ex + 4, ey + 10], fill=WHITE + (255,))
    return img

def bubble(img, box, title=None, col=GREEN, r=6):
    """dark glass panel with neon corner brackets and a title tag"""
    x0, y0, x1, y1 = box
    lay = Image.new("RGBA", img.size, (0, 0, 0, 0)); d = ImageDraw.Draw(lay)
    d.rectangle(box, fill=(4, 9, 7, 236))
    d.rectangle(box, outline=col + (90,), width=1)
    gl = Image.new("RGB", img.size); gd = ImageDraw.Draw(gl)
    L = 22
    for (cx, cy, sx, sy) in [(x0, y0, 1, 1), (x1, y0, -1, 1), (x0, y1, 1, -1), (x1, y1, -1, -1)]:
        gd.line([(cx, cy), (cx + sx * L, cy)], fill=col, width=3); gd.line([(cx, cy), (cx, cy + sy * L)], fill=col, width=3)
    img.alpha_composite(lay)
    out = add_glow(img, gl, (5,))
    img.paste(out)
    d = ImageDraw.Draw(img)
    for i in range(3):
        d.rectangle([x1 - 16 - i * 10, y0 + 8, x1 - 10 - i * 10, y0 + 14], fill=(col if i == 0 else tuple(c // 4 for c in col)) + (255,))
    if title:
        f = font(13, "mono"); tw = d.textlength(title, font=f)
        d.rectangle((x0 + 14, y0 - 9, x0 + 30 + tw, y0 + 10), fill=col + (255,))
        d.text((x0 + 22, y0 + 1), title, font=f, fill=INK + (255,), anchor="lm")

def dot_text(txt, pitch=5, r=2.0, size=13, col=GREEN):
    f = font(size, "bold")
    tmp = Image.new("L", (10, 10)); bb = ImageDraw.Draw(tmp).textbbox((0, 0), txt, font=f)
    w, h = bb[2] - bb[0] + 2, bb[3] - bb[1] + 2
    m = Image.new("L", (w, h), 0); ImageDraw.Draw(m).text((1 - bb[0], 1 - bb[1]), txt, font=f, fill=255)
    W, H = w * pitch + 30, h * pitch + 30
    core = Image.new("RGB", (W, H)); cd = ImageDraw.Draw(core)
    for y in range(h):
        for x in range(w):
            on = m.getpixel((x, y)) > 110
            cx, cy = 15 + x * pitch + pitch / 2, 15 + y * pitch + pitch / 2
            cd.ellipse([cx - r, cy - r, cx + r, cy + r], fill=col if on else (10, 24, 12))
    out = Image.new("RGBA", (W, H), (0, 0, 0, 0))
    glow = add_glow(Image.new("RGBA", (W, H), (0, 0, 0, 255)), core, (6, 2))
    alpha = glow.convert("L").point(lambda v: min(255, v * 3))
    out = glow.copy(); out.putalpha(alpha)
    return out

def logo(): return dot_text("DROP ZONE", 4, 1.7, 13, GREEN)

def knob_bg(size):
    S = size * SS; img = Image.new("RGBA", (S, S), (0, 0, 0, 0)); d = ImageDraw.Draw(img); c = S / 2
    for k in range(23):
        a = math.radians(135 + 270 * k / 22); r = S * 0.47
        d.ellipse([c + math.cos(a) * r - S * 0.022, c + math.sin(a) * r - S * 0.022, c + math.cos(a) * r + S * 0.022, c + math.sin(a) * r + S * 0.022], fill=(30, 70, 34, 255))
    R = S * 0.39
    d.ellipse([c - R, c - R, c + R, c + R], fill=(14, 16, 18, 255), outline=(60, 66, 72, 255), width=SS * 2)
    return img.resize((size, size), Image.LANCZOS)

def knob_fg(size):
    S = size * SS; img = Image.new("RGBA", (S, S), (0, 0, 0, 0)); d = ImageDraw.Draw(img); c = S / 2; R = S * 0.32
    for i in range(30):
        t = i / 29; rr = R * (1 - t * 0.9); v = int(26 + 26 * t)
        d.ellipse([c - rr, c - rr - t * S * 0.02, c + rr, c + rr - t * S * 0.02], fill=(v, v + 2, v + 4, 255))
    d.ellipse([c - R, c - R, c + R, c + R], outline=(90, 96, 104, 255), width=SS)
    d.rounded_rectangle([c - S * 0.028, c - R * 0.98, c + S * 0.028, c - R * 0.3], radius=S * 0.02, fill=GREEN + (255,))
    return img.resize((size, size), Image.LANCZOS)

def pill(on, w, h, col):
    S = SS; img = Image.new("RGBA", (w * S, h * S), (0, 0, 0, 0)); d = ImageDraw.Draw(img)
    box = (2 * S, 2 * S, (w - 2) * S, (h - 2) * S)
    if on:
        gl = Image.new("RGBA", img.size, (0, 0, 0, 0)); ImageDraw.Draw(gl).rectangle(box, fill=col + (200,))
        img.alpha_composite(gl.filter(ImageFilter.GaussianBlur(3 * S)))
        d.rectangle(box, fill=tuple(int(c * 0.55) for c in col) + (255,), outline=col + (255,), width=2 * S)
    else:
        d.rectangle(box, fill=(10, 16, 13, 255), outline=tuple(c // 3 for c in col) + (255,), width=2 * S)
    return img.resize((w, h), Image.LANCZOS)

# LED meter geometry (shared by every page)
LX, LW, LY, LH_ = 40, 32, 440, 30
def led_col(k):
    t = k / 31.0
    if t < 0.6: a, b, u = GREEN, CYAN, t / 0.6
    else: a, b, u = CYAN, MAG, (t - 0.6) / 0.4
    return tuple(int(a[i] + (b[i] - a[i]) * u) for i in range(3))
def led_img(col, w, h, on):
    img = Image.new("RGBA", (w, h), (0, 0, 0, 0)); d = ImageDraw.Draw(img)
    if on:
        g = Image.new("RGBA", (w, h), (0, 0, 0, 0)); ImageDraw.Draw(g).rectangle([3, 3, w - 4, h - 4], fill=col + (230,))
        img.alpha_composite(g.filter(ImageFilter.GaussianBlur(3)))
        d.rectangle([4, 4, w - 5, h - 5], fill=col + (255,))
        d.rectangle([5, 5, w - 6, 8], fill=(255, 255, 255, 120))
    else:
        d.rectangle([4, 4, w - 5, h - 5], fill=tuple(c // 7 for c in col) + (255,), outline=tuple(c // 3 for c in col) + (255,))
    return img
# ================================================================ JSON helpers
class O:
    def __init__(self, *pairs): self.pairs = list(pairs)
def cdumps(v):
    if isinstance(v, O): return "{" + ",".join("%s:%s" % (json.dumps(k), cdumps(x)) for k, x in v.pairs) + "}"
    if isinstance(v, list): return "[" + ",".join(cdumps(x) for x in v) + "]"
    if isinstance(v, float): return repr(v)
    return json.dumps(v)
def dumps(v, ind=0):
    sp = "  " * ind
    if isinstance(v, O):
        if not v.pairs: return "{}"
        return "{\n" + ",\n".join("%s  %s: %s" % (sp, json.dumps(k), dumps(x, ind + 1)) for k, x in v.pairs) + "\n" + sp + "}"
    if isinstance(v, list):
        if not v: return "[]"
        if all(not isinstance(x, (O, list)) for x in v): return "[" + ", ".join(dumps(x) for x in v) + "]"
        return "[\n" + ",\n".join(sp + "  " + dumps(x, ind + 1) for x in v) + "\n" + sp + "]"
    if isinstance(v, float): return repr(v)
    return json.dumps(v)
def bgd(colour="0"):
    return O(("version", 1), ("focussed", O(("version", 1), ("colour", colour), ("image", ""))), ("unfocussed", O(("version", 1), ("colour", colour), ("image", ""))))
def R(x, y, w, h): return "%d %d %d %d" % (x, y, w, h)
def bounds(rect, focus="No", show="Show", when="Always", inval=None):
    p = [("version", 2 if inval else 1), ("acceptsHWFocus", focus), ("showWhenDataModelInvalid", show), ("whenVisible", when), ("boundsType", "Absolute"), ("bounds", rect)]
    if inval: p.append(("additionalInvalidatingHandles", inval))
    return O(*p)
def entry(name, typ, data, rect, remap=None, focus="No", show="Show", when="Always", inval=None):
    return O(("version", 2), ("componentData", O(("version", 1), ("name", name), ("type", typ), ("data", data))),
             ("handle remapping", O(("version", 1), ("map", [O(("key", k), ("value", v)) for k, v in (remap or [])]))),
             ("bounds", bounds(rect, focus, show, when, inval)))
def comp(children, actions=None, bg=None, ignore=False):
    return O(("version", 2), ("actions", actions or []), ("backgroundData", bg or bgd()), ("ignoreMousePresses", ignore), ("disableCoarseDataWheel", False), ("componentsData", children))
def comp_repeat(children, n):
    return O(("version", 3), ("actions", []), ("backgroundData", bgd()), ("ignoreMousePresses", False), ("disableCoarseDataWheel", False), ("repeats", n), ("componentsData", children))
def step_row(lane, first):
    """32 step cells for one lane, built with repeats + {Increment} (keeps TUI.json small)."""
    cell = "cell%d" % lane
    if cell not in DEFS:
        DEFS[cell] = comp([entry("b", "Button", O(("version", 2), ("onImage", "step_%d_on.png" % lane), ("offImage", "step_off.png"), ("buttonId", 1),
                                                 ("numButtonsInGroup", 1), ("handleName", "Data"), ("gestureBehaviour", "Instant")), R(2, 0, CW - 4, LH - 6), focus="Yes", show="Hide"),
                           entry("m", "Image", image("step_mark_%d.png" % lane), R(2, 0, CW - 4, LH - 6), inval=["IndexedEnabling/1/3/Data"])])
    row = "row%d_%d" % (lane, first)
    if row not in DEFS:
        base = IDX["%s %d" % (SHORT[lane], first + 1)]
        DEFS[row] = comp_repeat([entry("c", cell, O(("version", 1), ("handleName", "Data")), R(0, 0, CW, LH - 6),
                                       remap=[("Data", "Parameter {Increment:Base=%d}" % base)], focus="Children")], 32)
    return row
def action(on, handler, handle="Data", extra=""): return O(("version", 1), ("onAction", on), ("handler", handler), ("handleName", handle), ("additionalData", extra))
def tstyle(size, colour, just="left verticallyCentred", fnt="Nexa", style="Bold", case="Original"):
    return O(("version", 1), ("font", O(("version", 1), ("name", fnt), ("style", style), ("height", float(size)))), ("colour", colour), ("justification", just), ("case", case))
def label(kind, size, colour, just="left verticallyCentred", text=None, handle="Data", fnt="Nexa", style="Bold", case="Original"):
    p = [("version", 1), ("textStyle", tstyle(size, colour, just, fnt, style, case)), ("type", kind), ("handleName", handle)]
    if kind == "Text": p.append(("text", text))
    return O(*p)
def image(img): return O(("version", 2), ("imageType", "Regular"), ("colour", "0"), ("image", img))
def text(name, rect, txt, size=12, colour=DIM, just="horizontallyCentred verticallyCentred", inval=None, fnt="Nexa"):
    return entry(name, "Label", label("Text", size, hx(colour), just, text=txt, handle="Invalid", fnt=fnt, case="Upper Case"), rect, inval=inval)
FOCUS = O(("version", 1), ("backgroundColour", "1a39ff14"), ("outlineColour", "ffffffff"), ("backgroundInset", 2.0), ("outlineThickness", 2.0))
STD = lambda ov: [action("Mouse Down", "Q-Link"), action("Double Click", "Show Overlay", "Data", ov), action("Enter Pressed", "Show Overlay", "Data", ov)]

DEFS = {}
def knob_def(W, H, K, vsize):
    kx = (W - K) // 2
    kids = [entry("focus", "Focus", FOCUS, R(0, 0, W, H), when="WhenFocussed"),
            entry("halo", "HaloDisplay", O(("version", 1), ("lineWidth", 4.0), ("lineColour", hx(CYAN)), ("clipColour", hx(YEL)), ("style", "Circular"),
                                           ("handleName", "Data"), ("arcMin", -0.75), ("arcMax", 0.75)), R(kx + 1, 3, K - 2, K - 2)),
            entry("knob", "Knob", O(("version", 4), ("knobType", "RotatingImage"), ("foregroundImage", "knob_fg_%d.png" % K), ("backgroundImage", "knob_bg_%d.png" % K),
                                    ("imageScale", 1.0), ("dragOrientation", "Vertical"), ("handleName", "Data")), R(kx, 2, K, K)),
            entry("value", "Label", label("Value", vsize, hx(WHITE), "horizontallyCentred verticallyCentred", fnt="Titillium Web", style="SemiBold"), R(0, H - vsize - 6, W, vsize + 4))]
    return comp(kids, STD("knob overlay"))
def browse_def(w, h, size):
    kids = [entry("focus", "Focus", FOCUS, R(0, 0, w, h), when="WhenFocussed"),
            entry("val", "Knob", O(("version", 4), ("knobType", "ValueSlider"), ("textStyle", tstyle(size, hx(WHITE), "left verticallyCentred", "Titillium Web", "SemiBold")),
                                   ("dragOrientation", "Vertical"), ("handleName", "Data")), R(8, 0, w - 16, h))]
    return comp(kids, STD("knob overlay"))
def overlay_knob():
    data = O(("version", 2), ("version", 1), ("actions", [O(("version", 1), ("onAction", "Focus Lost"), ("handler", "Focus Lost"), ("handleName", "Focus Lost"), ("additionalData", ""))]),
             ("overlayType", "Knob With Header"), ("scaleType", "Linear"), ("polarityType", "Unipolar"), ("showMinusSign", True), ("handleName", "Data"))
    return comp([entry("overlay", "KnobOverlay", data, "0 0 1280 800", focus="Yes")], ignore=True)

BIG = (112, 120, 66, 15)     # w, h, knob, value text size
SMALL = (78, 94, 44, 13)
class Panel:
    n = 0
    def __init__(self, x, y, w, h, title, col=PINK):
        self.x, self.y, self.w, self.h, self.title, self.col = x, y, w, h, title, col
        self.kids = []; Panel.n += 1; self.name = "panel%d" % Panel.n
    def knob(self, x, y, pname, lab, size=BIG, inval=None):
        W, H, K, vs = size; key = "knob%d" % K
        DEFS.setdefault(key, knob_def(W, H, K, vs))
        self.kids.append(entry("k_" + pname, key, O(("version", 1), ("handleName", "Data")), R(x, y, W, H), remap=[("Data", P(pname))], focus="Yes", show="Hide", inval=inval))
        self.kids.append(text("l_" + pname, R(x - 4, y + K + 4, W + 8, 14), lab, 11 if size == BIG else 10, DIM, inval=inval))
    def grid(self, names, labels, cols=2, x0=6, y0=22, size=BIG):
        W, H = size[0], size[1]
        for i, (n, l) in enumerate(zip(names, labels)):
            if n: self.knob(x0 + (i % cols) * W, y0 + (i // cols) * H, n, l, size)
    def browse(self, x, y, w, h, pname, lab, size=18):
        key = "browse_%d_%d" % (w, h); DEFS.setdefault(key, browse_def(w, h, size))
        self.kids.append(text("t_" + pname, R(x + 8, y, w, 12), lab, 10, self.col, "left verticallyCentred"))
        self.kids.append(entry("b_" + pname, key, O(("version", 1), ("handleName", "Data")), R(x, y + 12, w, h), remap=[("Data", P(pname))], focus="Yes", show="Hide"))
    def toggle(self, x, y, w, h, pname, lab, col=PINK):
        img = "pill_%d_%d_%s" % (w, h, "%02x%02x%02x" % col)
        PILLS.add((w, h, col))
        self.kids.append(entry("t_" + pname, "Button", O(("version", 2), ("onImage", img + "_on.png"), ("offImage", "pill_%d_%d_off.png" % (w, h)), ("buttonId", 1),
                                                           ("numButtonsInGroup", 1), ("handleName", P(pname)), ("gestureBehaviour", "Instant")), R(x, y, w, h), focus="Yes"))
        self.kids.append(text("tl_" + pname, R(x, y, w, h), lab, 12, WHITE))
    def add(self, e): self.kids.append(e)
    def entry(self):
        DEFS[self.name] = comp(self.kids)
        return entry(self.name, self.name, O(("version", 1), ("handleName", "Data")), R(self.x, self.y, self.w, self.h), focus="Children")
    def qrect(self, pad=5): return R(self.x - pad, self.y - pad, self.w + 2 * pad, self.h + 2 * pad)
PILLS = set()

def page(tabname, fn, sub, panels, extras, qcols, bgname, seed, deco=None):
    bg = scene(seed=seed)
    for p in panels: bubble(bg, (p.x, p.y, p.x + p.w, p.y + p.h), p.title, p.col)
    if deco: deco(bg)
    save(bg.convert("RGB"), bgname)
    kids = [entry("bg", "Image", image(bgname), R(0, 0, 1280, 628))] + extras + [p.entry() for p in panels]
    tab = O(("version", 1), ("tabName", tabname), ("fnKeyIndex", fn), ("fnKeySubIndex", sub), ("componentDefinition", comp(kids, bg=bgd(hx(INK)))),
            ("qlinkBoundsData", [p.qrect() for p in panels]))
    q = {}
    for c in range(4):
        for r in range(4):
            n = qcols[c][r]; q[13 + c - 4 * r] = IDX[n] if n else -1
    qmap = O(("Tab", fn + 1), ("SubTab", sub + 1), ("Bank Direction", "Column"), ("Q-Links", O(*[("Q-Link %d" % n, q[n]) for n in range(1, 17)])))
    return tab, qmap

# ================================================================ shared page parts
COLS = [16, 330, 644, 958]; PW, PY, PH = 306, 114, 262
def strip_entry():
    if "ledstrip" not in DEFS:
        kids = []
        for k in range(32):
            kids.append(entry("led%d" % k, "Image", image("led_on_%d.png" % k), R(k * LW, 0, LW, LH_),
                              inval=["RangedEnabling/%d/33/34/%s" % (k + 1, P("Progress"))]))
        kids.append(entry("drop", "Image", image("drop_on.png"), R(32 * LW + 14, -6, 150, LH_ + 12), inval=["IndexedEnabling/33/34/%s" % P("Progress")]))
        kids.append(entry("status", "Label", label("Value", 17, hx(GREEN), "left verticallyCentred", handle=P("Status"), fnt="Titillium Web", style="SemiBold"),
                          R(0, LH_ + 18, 760, 30)))
        DEFS["ledstrip"] = comp(kids)
    return entry("ledstrip", "ledstrip", O(("version", 1), ("handleName", "Data")), R(LX, LY, 32 * LW + 170, LH_ + 60))

def strip_deco(bg, title, blurb):
    d = ImageDraw.Draw(bg, "RGBA")
    bubble(bg, (16, 398, 1264, 540), "BUILD METER", GREEN)
    for k in range(32):
        bg.alpha_composite(led_img(led_col(k), LW, LH_, False), (LX + k * LW, LY))
        if k % 8 == 0: d.text((LX + k * LW + 2, LY - 13), ["BUILD", "1/4", "1/2", "3/4"][k // 8], font=font(10, "mono"), fill=(110, 170, 120, 255))
    x = LX + 32 * LW + 14
    d.rectangle([x + 4, LY - 2, x + 146, LY + LH_ + 2], fill=(30, 6, 20, 255), outline=(110, 20, 70, 255), width=2)
    d.text((x + 75, LY + LH_ / 2), "DROP", font=font(20, "bold"), fill=(90, 20, 60, 255), anchor="mm")
    d.text((LX + 780, LY + LH_ + 33), blurb, font=font(12, "cond"), fill=(120, 170, 130, 255), anchor="lm")
    bg.alpha_composite(logo(), (4, 30))
    d = ImageDraw.Draw(bg, "RGBA")
    d.text((404, 72), "ECHOSCAPE  //  " + title, font=font(16, "mono"), fill=WHITE + (235,), anchor="lm")

def drop_lamp():
    w, h = 150, LH_ + 12
    img = Image.new("RGBA", (w, h), (0, 0, 0, 0))
    g = Image.new("RGBA", (w, h), (0, 0, 0, 0)); ImageDraw.Draw(g).rectangle([6, 6, w - 6, h - 6], fill=MAG + (255,))
    img.alpha_composite(g.filter(ImageFilter.GaussianBlur(5)))
    d = ImageDraw.Draw(img); d.rectangle([8, 8, w - 8, h - 8], fill=MAG + (255,))
    d.text((w / 2, h / 2), "DROP", font=font(22, "bold"), fill=WHITE + (255,), anchor="mm")
    return img

def mk_page(tabname, fn, sub, title, blurb, panels, qcols, seed, extra_deco=None, extras=None):
    def deco(bg):
        strip_deco(bg, title, blurb)
        if extra_deco: extra_deco(bg)
    return page(tabname, fn, sub, panels, [strip_entry()] + (extras or []), qcols, "bg_%s.png" % tabname.lower().replace(" ", "_").replace("+", ""), seed, deco)

def P4(i, title, col, names, labels, size=None):
    p = Panel(COLS[i], PY, PW, PH, title, col)
    p.grid(names, labels, cols=2, x0=(PW - 2 * BIG[0]) // 2, y0=18)
    return p

def note(p, y, txt, size=12, col=DIM, x=14, w=None):
    p.add(text("n%d_%d" % (x, y), R(x, y, w or PW - 28, 18), txt, size, col, "left verticallyCentred", fnt="Titillium Web"))
def cell_note(p, lines, col=DIM):
    """two or three short lines in the empty bottom-right knob cell"""
    for i, ln in enumerate(lines): note(p, 156 + i * 18, ln, 12, col, x=PW // 2 + 8, w=PW // 2 - 16)

# ================================================================ pages
def tab_main():
    a = P4(0, "FILL", GREEN, ["Trigger", "Phrase", "Build", "Hype"], ["TRIGGER", "PHRASE", "BUILD", "HYPE"])
    b = P4(1, "KEY", CYAN, ["Key", "Scale", "Seed", None], ["KEY", "SCALE", "SEED", ""])
    b.toggle(PW // 2 + 14, 22 + BIG[1] + 30, 120, 40, "Soft Clip", "SOFT CLIP", CYAN)
    c = P4(2, "OUTPUT", UV, ["Candy Level", "FX Mix", "Volume", "Verb Level"], ["CANDY LEVEL", "FX MIX", "VOLUME", "VERB LEVEL"])
    d = Panel(COLS[3], PY, PW, PH, "FIRE", MAG)
    d.toggle(24, 26, PW - 48, 110, "Fire", "", MAG)
    d.add(text("firebig", R(24, 26, PW - 48, 110), "FIRE", 40, WHITE))
    note(d, 156, "Trigger = Manual: FIRE starts the build", 12, WHITE)
    note(d, 176, "on the next bar and drops BUILD bars later.", 12, WHITE)
    note(d, 204, "Phrase: drops on bar 1 of every phrase", 12, DIM)
    note(d, 224, "while the MPC plays. Free: runs stopped.", 12, DIM)
    return mk_page("DROP ZONE", 0, 0, "EAR CANDY FILL + DROP MACHINE", "phrase + build set the length  ·  hype scales the build", [a, b, c, d],
                   [["Trigger", "Phrase", "Build", "Hype"], ["Key", "Scale", "Seed", "Soft Clip"], ["Candy Level", "FX Mix", "Volume", "Verb Level"], ["Fire", "Drop Gap", "Hype", "Candy Level"]], 1)

def tab_rise():
    a = P4(0, "NOISE RISER", GREEN, ["Noise Riser", "Noise Tone", "Riser Curve", None], ["LEVEL", "TONE", "CURVE", ""])
    cell_note(a, ["white noise", "whoosh that", "opens up"])
    b = P4(1, "SAW RISER", CYAN, ["Saw Riser", "Saw Range", "Saw Detune", None], ["LEVEL", "RANGE", "DETUNE", ""])
    cell_note(b, ["supersaw", "pitch climb", "in your key"])
    c = P4(2, "SNARE ROLL", AMBER, ["Snare Roll", "Roll Start", "Roll Pitch", None], ["LEVEL", "START", "PITCH UP", ""])
    cell_note(c, ["doubles speed", "at 1/2, 3/4", "and 7/8"])
    d = P4(3, "SWELL + ENDLESS", UV, ["Reverse Swell", "Swell Length", "Endless Riser", "Endless Speed"], ["SWELL", "LENGTH", "ENDLESS", "SPEED"])
    return mk_page("RISE", 1, 0, "THE BUILD", "everything here rises over the BUILD bars", [a, b, c, d],
                   [["Noise Riser", "Noise Tone", "Riser Curve", "Hype"], ["Saw Riser", "Saw Range", "Saw Detune", "Key"],
                    ["Snare Roll", "Roll Start", "Roll Pitch", "Build"], ["Reverse Swell", "Swell Length", "Endless Riser", "Endless Speed"]], 2)

def tab_drop():
    a = P4(0, "IMPACT", MAG, ["Impact", "Impact Decay", "Impact Tone", None], ["LEVEL", "DECAY", "TONE", ""])
    b = P4(1, "SUB DROP", GREEN, ["Sub Drop", "Sub Glide", "Sub Length", "Sub Octave"], ["LEVEL", "GLIDE DOWN", "LENGTH", "OCTAVE"])
    c = P4(2, "DOWNLIFTER", CYAN, ["Downlifter", "Down Length", None, None], ["LEVEL", "LENGTH", "", ""])
    cell_note(c, ["falling noise", "after the drop"])
    d = P4(3, "GAP + THROW", AMBER, ["Drop Gap", "Echo Throw", "Throw Length", "Tape Stop"], ["GAP", "ECHO THROW", "THROW LEN", "TAPE STOP"])
    return mk_page("DROP", 1, 1, "THE DROP", "the gap mutes the track (and the risers) right before the drop", [a, b, c, d],
                   [["Impact", "Impact Decay", "Impact Tone", "Verb Level"], ["Sub Drop", "Sub Glide", "Sub Length", "Sub Octave"],
                    ["Downlifter", "Down Length", "Key", "Candy Level"], ["Drop Gap", "Echo Throw", "Throw Length", "Tape Stop"]], 3)

def tab_candy():
    a = P4(0, "LASER ZAPS", GREEN, ["Laser Zaps", "Zap Rate", "Zap Where", "Zap Sweep"], ["LEVEL", "RATE", "WHERE", "SWEEP"])
    b = P4(1, "CHIP ARP", CYAN, ["Chip Arp", "Arp Chord", "Arp Rate", "Arp Octaves"], ["LEVEL", "CHORD", "RATE", "OCTAVES"])
    c = P4(2, "ARP MOTION", UV, ["Arp Pattern", "Arp Where", "Arp Echo", None], ["PATTERN", "WHERE", "ECHO", ""])
    d = P4(3, "KEY", AMBER, ["Key", "Scale", "Seed", None], ["KEY", "SCALE", "SEED (RANDOM)", ""])
    return mk_page("CANDY", 1, 2, "EAR CANDY", "8-bit pulse arps + falling laser zaps, in key", [a, b, c, d],
                   [["Laser Zaps", "Zap Rate", "Zap Where", "Zap Sweep"], ["Chip Arp", "Arp Chord", "Arp Rate", "Arp Octaves"],
                    ["Arp Pattern", "Arp Where", "Arp Echo", "Echo Time"], ["Key", "Scale", "Seed", "Candy Level"]], 4)

def tab_shouts():
    WP = 410
    a = Panel(16, PY, WP, PH, "SHOUT A  (BEFORE THE DROP)", GREEN)
    a.browse(8, 12, WP - 16, 40, "Shout A", "SAMPLE", 18)
    for i, (n, l) in enumerate([("Shout A Level", "LEVEL"), ("Shout A Pitch", "PITCH"), ("Shout A When", "WHEN")]):
        a.knob(14 + i * 130, 92, n, l, BIG)
    b = Panel(16 + WP + 14, PY, WP, PH, "SHOUT B  (THE DROP)", MAG)
    b.browse(8, 12, WP - 16, 40, "Shout B", "SAMPLE", 18)
    for i, (n, l) in enumerate([("Shout B Level", "LEVEL"), ("Shout B Pitch", "PITCH"), ("Shout B When", "WHEN")]):
        b.knob(14 + i * 130, 92, n, l, BIG)
    x3 = 16 + 2 * (WP + 14); w3 = 1264 - x3
    c = Panel(x3, PY, w3, PH, "SHOUT FX", CYAN)
    c.knob(12, 22, "Shout Chop", "CHOP", BIG); c.knob(12 + BIG[0] + 8, 22, "Shout Echo", "ECHO", BIG)
    c.toggle(14, 160, w3 - 28, 36, "Rescan", "RESCAN FOLDER", CYAN)
    c.add(text("h1", R(14, 204, w3 - 28, 18), "Your WAVs go in a folder", 12, WHITE, "left verticallyCentred", fnt="Titillium Web"))
    c.add(text("h2", R(14, 222, w3 - 28, 18), "DropZone_Shouts on the drive", 12, AMBER, "left verticallyCentred", fnt="Titillium Web"))
    c.add(text("h3", R(14, 240, w3 - 28, 18), "(or the plugin's Content/Shouts)", 11, DIM, "left verticallyCentred", fnt="Titillium Web"))
    return mk_page("SHOUTS", 2, 0, "ECHOED SHOUTS", "your own vocal one-shots, pitched, chopped and echoed", [a, b, c],
                   [["Shout A", "Shout A Level", "Shout A Pitch", "Shout A When"], ["Shout B", "Shout B Level", "Shout B Pitch", "Shout B When"],
                    ["Shout Chop", "Shout Echo", "Echo Time", "Echo Feedback"], ["Rescan", "Echo Tone", "Echo Width", "Verb Level"]], 5)

def tab_space():
    a = P4(0, "PING-PONG ECHO", CYAN, ["Echo Time", "Echo Feedback", "Echo Tone", "Echo Width"], ["TIME", "FEEDBACK", "TONE", "WIDTH"])
    b = P4(1, "REVERB", UV, ["Verb Size", "Verb Level", "Wash", None], ["SIZE", "LEVEL", "WASH (INPUT)", ""])
    c = P4(2, "ECHO SENDS", GREEN, ["Shout Echo", "Arp Echo", "Echo Throw", "Throw Length"], ["SHOUTS", "ARP", "THROW", "THROW LEN"])
    d = P4(3, "OUTPUT", AMBER, ["Candy Level", "FX Mix", "Volume", "Width"], ["CANDY", "FX MIX", "VOLUME", "WIDTH"])
    return mk_page("SPACE", 2, 1, "ECHO + REVERB", "throws send the track's last moment into the echo", [a, b, c, d],
                   [["Echo Time", "Echo Feedback", "Echo Tone", "Echo Width"], ["Verb Size", "Verb Level", "Wash", "Impact Decay"],
                    ["Shout Echo", "Arp Echo", "Echo Throw", "Throw Length"], ["Candy Level", "FX Mix", "Volume", "Width"]], 6)

def tab_sweep():
    a = P4(0, "FILTER SWEEP", GREEN, ["Sweep", "Sweep Amount", "Sweep Res", None], ["TYPE", "AMOUNT", "RESONANCE", ""])
    cell_note(a, ["snaps open", "on the drop"])
    b = P4(1, "DYNAMICS", CYAN, ["Build Duck", "Wash", "Hype", "FX Mix"], ["DUCK", "WASH", "HYPE", "FX MIX"])
    c = P4(2, "GAP", MAG, ["Drop Gap", "Tape Stop", None, None], ["GAP", "TAPE STOP", "", ""])
    cell_note(c, ["silence or a", "tape stop", "before the drop"])
    d = P4(3, "THROW", AMBER, ["Echo Throw", "Throw Length", "Echo Time", "Echo Feedback"], ["THROW", "LENGTH", "ECHO TIME", "FEEDBACK"])
    return mk_page("SWEEP", 3, 0, "TRACK FX: SWEEP", "these process the track you insert Drop Zone on", [a, b, c, d],
                   [["Sweep", "Sweep Amount", "Sweep Res", "Hype"], ["Build Duck", "Wash", "Hype", "FX Mix"],
                    ["Drop Gap", "Tape Stop", "Stutter", "Switches"], ["Echo Throw", "Throw Length", "Echo Time", "Echo Feedback"]], 7)

def tab_chop():
    a = P4(0, "STUTTER", GREEN, ["Stutter", "Stutter Length", "Stutter Pitch", None], ["AMOUNT", "LENGTH", "PITCH UP", ""])
    cell_note(a, ["repeats get", "faster and", "higher"])
    b = P4(1, "QUICK SWITCHES", MAG, ["Switches", "Switch Where", "Switch Rate", "Seed"], ["AMOUNT", "WHERE", "RATE", "SEED"])
    c = P4(2, "TAPE STOP", CYAN, ["Tape Stop", "Drop Gap", None, None], ["TAPE STOP", "GAP", "", ""])
    note(c, 156, "switch moves:", 12, WHITE, x=PW // 2 + 8, w=PW // 2 - 16)
    cell_note(c, ["", "mute, reverse,", "repeat, oct down,", "4x roll"], WHITE)
    d = P4(3, "TIMING", UV, ["Build", "Phrase", "Trigger", "Hype"], ["BUILD", "PHRASE", "TRIGGER", "HYPE"])
    return mk_page("CHOP", 3, 1, "TRACK FX: CHOP", "stutter wins over switches; tape stop wins over both", [a, b, c, d],
                   [["Stutter", "Stutter Length", "Stutter Pitch", "Hype"], ["Switches", "Switch Where", "Switch Rate", "Seed"],
                    ["Tape Stop", "Drop Gap", "Build", "Phrase"], ["Build", "Phrase", "Trigger", "Hype"]], 8)


# ================================================================ 1.1 pages
def lane_bars(name, base, x, y, w, h, col, bipolar):
    """16 drag-to-draw bars (ColourBar sliders) bound to consecutive parameters, built with repeats"""
    bw = w // 16
    if name not in DEFS:
        DEFS[name] = comp_repeat([entry("bar", "Slider", O(("version", 2), ("sliderType", "ColourBar"), ("direction", "Vertical"), ("backgroundColour", "ff0c1410"),
                                                           ("outlineColour", hx(tuple(c // 2 for c in col))), ("valueColour", hx(col)), ("isBipolar", bipolar), ("handleName", "Data")),
                                        R(2, 0, bw - 4, h), focus="Yes", show="Hide", remap=[("Data", "Parameter {Increment:Base=%d}" % base)])], 16)
    return entry(name, name, O(("version", 1), ("handleName", "Data")), R(x, y, bw * 16, h), focus="Children")

LW3, LX3 = 404, [16, 438, 860]
def tab_ramp(fx, fn, sub, seed):
    fxn = ["Gate", "Repeat", "Glitch"][fx]
    cols = [GREEN, CYAN, MAG]
    what = ["VOLUME", "INTENSITY", "PITCH"]
    hint = [["level of the effect over the ramp", "(80% = unity)"],
            ["Gate: rate 1/4 .. 1/64", "Repeat: slice 1/8 .. 1/128", "Glitch: amount"][fx:fx + 1] + ["0 = effect off"],
            ["-12 .. +12 semitones", "centre = no shift"]]
    panels = []
    for l in range(3):
        pn = Panel(LX3[l], PY, LW3, PH, "%s %s" % (fxn.upper(), what[l]), cols[l])
        base = IDX["%s %s 1" % (fxn, ["Vol", "Int", "Pitch"][l])]
        pn.add(lane_bars("lane_%d_%d" % (fx, l), base, 10, 22, 384, 172, cols[l], l == 2))
        pn.browse(10, 200, 200, 34, "%s %s Shape" % (fxn, ["Vol", "Int", "Pitch"][l]), "DRAW A SHAPE", 15)
        for i, ln in enumerate(hint[l]): pn.add(text("h%d" % i, R(220, 210 + i * 16, 176, 16), ln, 10, DIM, "left verticallyCentred", fnt="Titillium Web"))
        panels.append(pn)
    c = Panel(16, 556, 1248, 64, "RAMP", cols[fx])
    c.toggle(12, 12, 120, 40, "%s On" % fxn, "%s ON" % fxn.upper(), cols[fx])
    c.browse(150, 4, 230, 34, "%s Mix" % fxn, "MIX", 15)
    c.browse(400, 4, 260, 34, "Ramp Region", "RAMP REGION (ALL 3 FX)", 15)
    c.browse(680, 4, 260, 34, "Ramp Bus", "APPLY TO (ALL 3 FX)", 15)
    if fx == 0: c.browse(960, 4, 270, 34, "Gate Smooth", "EDGE SMOOTHING", 15)
    else: c.add(text("ord", R(960, 14, 280, 30), "chain: repeat > glitch > gate", 12, DIM, "left verticallyCentred", fnt="Titillium Web"))
    panels.append(c)
    q = [["%s Vol Shape" % fxn, "%s Vol 1" % fxn, "%s Vol 9" % fxn, "%s Vol 16" % fxn],
         ["%s Int Shape" % fxn, "%s Int 1" % fxn, "%s Int 9" % fxn, "%s Int 16" % fxn],
         ["%s Pitch Shape" % fxn, "%s Pitch 1" % fxn, "%s Pitch 9" % fxn, "%s Pitch 16" % fxn],
         ["%s On" % fxn, "%s Mix" % fxn, "Ramp Region", "Ramp Bus"]]
    blurb = ["draw it: drag the bars, or pick a shape", "draw it: drag the bars, or pick a shape", "draw it: drag the bars, or pick a shape"][fx]
    return mk_page(fxn.upper(), fn, sub, "RAMP FX: " + fxn.upper(), blurb, panels, q, seed)

def tab_samples():
    a = Panel(16, PY, 620, PH, "FX SAMPLE  (RISERS / SWEEPS / LOOPS)", GREEN)
    a.browse(8, 12, 604, 40, "FX Sample", "SAMPLE", 18)
    for i, (n, l) in enumerate([("FX Sample Level", "LEVEL"), ("FX Sample Mode", "MODE"), ("FX Sample Pitch", "PITCH"), ("FX Sample Rise", "RISE"), ("FX Sample Echo", "ECHO")]):
        a.knob(12 + i * 120, 104, n, l, BIG)
    a.add(text("fx1", R(14, 66, 600, 18), "end at drop: lands on the gap  ·  fit to build: stretched over the build  ·  loop: repeats", 11, DIM, "left verticallyCentred", fnt="Titillium Web"))
    b = Panel(650, PY, 300, PH, "ENDLESS RISER", CYAN)
    b.grid(["Endless Riser", "Endless Speed", "Width", "Candy Level"], ["LEVEL", "SPEED", "WIDTH", "CANDY"], cols=2, x0=(300 - 2 * BIG[0]) // 2, y0=18)
    c = Panel(964, PY, 300, PH, "YOUR WAVS", AMBER)
    c.toggle(14, 22, 272, 40, "Rescan", "RESCAN FOLDERS", AMBER)
    for i, (ln, colr) in enumerate([("Samples (risers, FX, impacts):", WHITE), ("DropZone_Samples", AMBER), ("on the root of your drive", DIM),
                                     ("Shouts:", WHITE), ("DropZone_Shouts", AMBER), ("sub-folders work (2 deep)", DIM), ("9 starter WAVs are built in", DIM)]):
        c.add(text("w%d" % i, R(14, 76 + i * 24, 272, 20), ln, 12, colr, "left verticallyCentred", fnt="Titillium Web"))
    return mk_page("SAMPLES", 0, 1, "SAMPLE LAYER", "your WAVs play over the build and follow the timeline", [a, b, c],
                   [["FX Sample", "FX Sample Level", "FX Sample Mode", "FX Sample Rise"], ["Endless Riser", "Endless Speed", "Width", "Candy Level"],
                    ["FX Sample Pitch", "FX Sample Echo", "Rescan", "Hype"], ["Build", "Phrase", "Drop Gap", "Volume"]], 9)

def tab_impact():
    a = Panel(16, PY, 620, PH, "IMPACT SAMPLE", MAG)
    a.browse(8, 12, 604, 40, "Impact Sample", "SAMPLE", 18)
    for i, (n, l) in enumerate([("Impact Source", "SOURCE"), ("Impact Sample Level", "LEVEL"), ("Impact Sample Pitch", "PITCH"), ("Reverse Lead-in", "REVERSE IN"), ("Impact Echo", "ECHO")]):
        a.knob(12 + i * 120, 104, n, l, BIG)
    a.add(text("im1", R(14, 66, 600, 18), "reverse in: the sample played backwards, sucking into the drop", 11, DIM, "left verticallyCentred", fnt="Titillium Web"))
    b = Panel(650, PY, 300, PH, "THUNDER", AMBER)
    b.grid(["Thunder", "Thunder Size", "Echo Time", "Echo Feedback"], ["THUNDER", "SIZE", "ECHO TIME", "FEEDBACK"], cols=2, x0=(300 - 2 * BIG[0]) // 2, y0=18)
    c = Panel(964, PY, 300, PH, "SYNTH IMPACT", GREEN)
    c.grid(["Impact", "Impact Decay", "Impact Tone", "Sub Drop"], ["LEVEL", "DECAY", "TONE", "SUB DROP"], cols=2, x0=(300 - 2 * BIG[0]) // 2, y0=18)
    return mk_page("IMPACT", 2, 2, "IMPACT DESIGNER", "source: synth, your WAV, or both  ·  thunder = huge dark reverb", [a, b, c],
                   [["Impact Sample", "Impact Source", "Impact Sample Level", "Impact Sample Pitch"], ["Thunder", "Thunder Size", "Impact Echo", "Reverse Lead-in"],
                    ["Impact", "Impact Decay", "Impact Tone", "Sub Drop"], ["Echo Time", "Echo Feedback", "Drop Gap", "Volume"]], 10)


# ================================================================ 1.2 sample-kit pages
KIT_X = [16, 330, 644, 958]
def kit_sound(col_i, slot, col):
    pn = Panel(KIT_X[col_i], PY, 306, PH, slot.upper() + "  ·  SOUND", col)
    pn.browse(8, 8, 290, 40, slot + " Sample", "WAV", 16)
    for k, (n, l) in enumerate([("Level", "LEVEL"), ("Mode", "MODE"), ("Loop Len", "LOOP LEN"), ("Pitch", "PITCH"), ("Echo", "ECHO"), ("Verb", "VERB")]):
        pn.knob(14 + (k % 3) * 98, 58 + (k // 3) * 100, slot + " " + n, l, SMALL)
    return pn
def kit_shape(col_i, slot, col, title, names, labels):
    pn = Panel(KIT_X[col_i], PY, 306, PH, slot.upper() + "  ·  " + title, col)
    if len(names) <= 4:
        pn.grid([slot + " " + n for n in names], labels, cols=2, x0=(306 - 2 * BIG[0]) // 2, y0=18)
    else:
        for k, (n, l) in enumerate(zip(names, labels)):
            pn.knob(14 + (k % 3) * 98, 18 + (k // 3) * 116, slot + " " + n, l, SMALL)
    return pn
def kit_q(slot, a, b):
    return [[slot + " " + x for x in a], [slot + " " + x for x in b]]

PERC_X = (["Roll Start", "Density", "Rise", "Where"], ["ROLL START", "DENSITY", "PITCH RISE", "WHERE"])
RISER_X = (["Density", "Swell", "Rise", "Bright"], ["DENSITY", "SWELL", "PITCH RISE", "BRIGHT"])
CANDY_X = (["Rate", "Where", "Chance", "Spread"], ["RATE", "WHERE", "CHANCE", "PITCH SPREAD"])
HIT_X = (["Lowpass", "Sub", "Drive", "Reverse In", "Offset", "Thunder"], ["LOWPASS", "SUB", "DRIVE", "REVERSE IN", "OFFSET", "THUNDER"])

def tab_kit2(tabname, fn, sub, title, blurb, slots, cols, extras, seed):
    panels, q = [], []
    for i, sl in enumerate(slots):
        panels.append(kit_sound(2 * i, sl, cols[i]))
        panels.append(kit_shape(2 * i + 1, sl, cols[i], extras[2], extras[0], extras[1]))
        q += kit_q(sl, ["Sample", "Level", "Mode", "Pitch"], extras[0][:4])
    return mk_page(tabname, fn, sub, title, blurb, panels, q, seed)

def tab_perc(): return tab_kit2("PERC", 0, 1, "PERC ROLLS", "hits speed up into the drop", ["Perc 1", "Perc 2"], [AMBER, MAG], PERC_X + ("ROLL",), 14)
def tab_risers(): return tab_kit2("RISERS", 0, 2, "RISER LAYERS", "one-shot ends at the gap  ·  loop = tempo-matched", ["Riser 1", "Riser 2"], [GREEN, CYAN], RISER_X + ("SWELL",), 15)
def tab_earcandy(): return tab_kit2("EAR CANDY", 1, 3, "EAR CANDY SLOTS", "one-shots on the grid, in key  ·  loops gated", ["Candy 1", "Candy 2"], [CYAN, UV], CANDY_X + ("PATTERN",), 16)
def tab_impacts():
    panels, q = [], []
    for i, (sl, col) in enumerate([("Impact 1", MAG), ("Impact 2", AMBER)]):
        panels.append(kit_sound(2 * i, sl, col)); panels.append(kit_shape(2 * i + 1, sl, col, "FX", HIT_X[0], HIT_X[1]))
        q += [[sl + " " + x for x in ["Sample", "Level", "Pitch", "Echo"]], [sl + " " + x for x in ["Lowpass", "Sub", "Drive", "Thunder"]]]
    return mk_page("IMPACTS", 2, 2, "IMPACTS", "lowpass, sub-octave, drive, echo, verb, thunder", panels, q, 17)
def tab_cymbal():
    a = kit_sound(0, "Cymbal", WHITE if False else CYAN)
    b = kit_shape(1, "Cymbal", CYAN, "FX", HIT_X[0], HIT_X[1])
    c = P4(2, "THUNDER", AMBER, ["Thunder Size", "Thunder", "Echo Time", "Echo Feedback"], ["SIZE", "SYNTH SEND", "ECHO TIME", "FEEDBACK"])
    d = P4(3, "SYNTH IMPACT", GREEN, ["Impact", "Impact Decay", "Impact Tone", "Sub Drop"], ["LEVEL", "DECAY", "TONE", "SUB DROP"])
    return mk_page("CYMBAL", 2, 3, "CYMBAL + THUNDER", "drop = impact 1 + impact 2 + cymbal", [a, b, c, d],
                   [["Cymbal Sample", "Cymbal Level", "Cymbal Pitch", "Cymbal Echo"], ["Cymbal Lowpass", "Cymbal Sub", "Cymbal Drive", "Cymbal Thunder"],
                    ["Thunder Size", "Thunder", "Echo Time", "Echo Feedback"], ["Impact", "Impact Decay", "Impact Tone", "Sub Drop"]], 18)

# ================================================================ main
def main():
    for K in (66, 44):
        save(knob_bg(K), "knob_bg_%d.png" % K); save(knob_fg(K), "knob_fg_%d.png" % K)
    for k in range(32): save(led_img(led_col(k), LW, LH_, True), "led_on_%d.png" % k)
    save(drop_lamp(), "drop_on.png")
    DEFS["knob overlay"] = overlay_knob()
    tabs, qmaps = [], []
    for t, q in [tab_main(), tab_perc(), tab_risers(), tab_rise(), tab_drop(), tab_candy(), tab_earcandy(), tab_shouts(), tab_space(), tab_impacts(), tab_cymbal(),
                 tab_sweep(), tab_chop(), tab_ramp(0, 3, 2, 11), tab_ramp(1, 3, 3, 12), tab_ramp(2, 3, 4, 13)]:
        tabs.append(t); qmaps.append(q)
    for (w, h, col) in sorted(PILLS):
        save(pill(True, w, h, col), "pill_%d_%d_%02x%02x%02x_on.png" % (w, h, col[0], col[1], col[2])); save(pill(False, w, h, col), "pill_%d_%d_off.png" % (w, h))
    repl = []
    for p in PARAMS:
        if " Shape" not in p["name"] and False: pass
        if p["kind"] == "bool": repl.append(O(("key", "Parameter %d" % p["index"]), ("value", ["Off", "On"])))
        elif p["choices"]: repl.append(O(("key", "Parameter %d" % p["index"]), ("value", p["choices"])))
    defs = [O(("key", k), ("value", v)) for k, v in DEFS.items()]
    tui = O(("pageData", O(("version", 1), ("componentDefinitions", O(("version", 2), ("importFiles", []), ("localComponentDefinitions", defs))),
                           ("replacementStrings", repl), ("info", O(("version", 1), ("type", "CompleteDescription"))), ("tabs", tabs))))
    open(os.path.join(OUT, "TUI.json"), "w").write(cdumps(tui) + "\n")
    prog = ["Hype", "Candy Level", "FX Mix", "Volume", "Build", "Phrase", "Fire", "Drop Gap",
            "Noise Riser", "Saw Riser", "Snare Roll", "Impact", "Sub Drop", "Stutter", "Switches", "Sweep Amount"]
    ql = O(("version", 4), ("info", O(("version", 1), ("type", "CompleteDescription"))), ("Screen Mode Q-Links", O(("version", 4), ("map", qmaps))),
           ("Program Mode Q-Links", O(*[("Q-Link %d" % (n + 1), IDX[prog[n]]) for n in range(16)])))
    open(os.path.join(OUT, "Q-Links.json"), "w").write(dumps(ql) + "\n")
    print("skin written:", len(tabs), "tabs,", len(DEFS), "components")

if __name__ == "__main__":
    main()
