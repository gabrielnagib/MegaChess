#!/usr/bin/env python3
"""Visual editor for the PSG sound effects in src/sfx.c (see SOUND.md).

    make sfx-edit             (or: python3 tools/sfx_editor.py [--port 8765] [--no-browser])

Serves tools/sfx_editor.html on http://localhost:8765. The page plays the effects with an imitation
of the PSG and the same player logic as src/sfx.c. "Save" writes the tables back into src/sfx.c and
the enum in inc/sfx.h; everything else in those files is left as it was. A copy of the previous
versions goes to out/sfx_backup/ on every save.
"""
import argparse
import json
import os
import re
import shutil
import sys
import time
import webbrowser
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SFX_C = os.path.join(ROOT, "src", "sfx.c")
SFX_H = os.path.join(ROOT, "inc", "sfx.h")
HTML = os.path.join(ROOT, "tools", "sfx_editor.html")
BACKUP = os.path.join(ROOT, "out", "sfx_backup")

RATES = {"HISS": 1, "MID": 2, "RUMBLE": 3}
RATE_NAMES = {v: k for k, v in RATES.items()}
NOTE_RE = re.compile(r"^([A-G])(s?)(\d)$")
NAME_RE = re.compile(r"^[a-z][a-z0-9_]{0,23}$")
# names that would clash with C keywords, libc or the macros in sfx.c if used as the table identifier
RESERVED = set("""auto break case char const continue default do double else enum extern float for goto if
inline int long register restrict return short signed sizeof static struct switch typedef union unsigned
void volatile while bool true false select time exit free abs rand signal read write open close round
random index main printf puts malloc calloc realloc memset memcpy sin cos tan log exp pow sqrt floor ceil
div kill pause sleep wait clock remove rename link sync fork pipe dup system alarm
effects sfx_names cur playing age silence u8 u16 u32 s8 s16 s32 Step""".split())
MACROS = {"TONE", "SWEEP", "NOISE", "REST", "END", "HISS", "MID", "RUMBLE", "TONE_CH", "NOISE_CH"}

SOUNDS_START = re.compile(r"^/\*[- ]*the sounds \*/\s*$", re.M)
SOUNDS_END = re.compile(r"^/\* same order as", re.M)
NOTES_BLOCK = re.compile(r"(/\* note frequencies[^\n]*\*/\n)((?:#define[^\n]*\n)*)")
EFFECTS_ARR = re.compile(r"static const Step \*const effects\[SFX_COUNT\] = \{.*?\};", re.S)
NAMES_ARR = re.compile(r"const char \*const sfx_names\[SFX_COUNT\] = \{.*?\};", re.S)
ENUM_BLOCK = re.compile(r"enum \{.*?SFX_COUNT\s*\};", re.S)


RAW = {}    # table identifier -> its source text, so unedited tables keep their hand formatting


class EditError(Exception):
    pass


def note_hz(token):
    m = NOTE_RE.match(token)
    if not m:
        return None
    semis = {"C": 0, "D": 2, "E": 4, "F": 5, "G": 7, "A": 9, "B": 11}[m.group(1)] + (1 if m.group(2) else 0)
    midi = 12 * (int(m.group(3)) + 1) + semis
    return round(440 * 2 ** ((midi - 69) / 12))


def read(path):
    with open(path, encoding="utf-8") as f:
        return f.read()


def split_top(s):
    """split on commas that are not inside parentheses"""
    out, depth, cur = [], 0, ""
    for ch in s:
        if ch == "(":
            depth += 1
        elif ch == ")":
            depth -= 1
        if ch == "," and depth == 0:
            out.append(cur.strip())
            cur = ""
        else:
            cur += ch
    if cur.strip():
        out.append(cur.strip())
    return out


def strip_comments(s):
    return re.sub(r"/\*.*?\*/|//[^\n]*", " ", s, flags=re.S)


# ------------------------------------------------------------------ parse
def parse():
    c = read(SFX_C)
    notes = {}
    m = NOTES_BLOCK.search(c)
    if m:
        for name, val in re.findall(r"#define\s+(\w+)\s+(\d+)", m.group(2)):
            notes[name] = int(val)

    def num(tok, what):
        tok = tok.strip()
        if re.fullmatch(r"-?\d+", tok):
            return int(tok)
        if tok in notes:
            return tok
        raise EditError(f"can't read {what} '{tok}' in src/sfx.c")

    s0, s1 = SOUNDS_START.search(c), SOUNDS_END.search(c)
    if not s0 or not s1:
        raise EditError("couldn't find the '/* --- the sounds */' section in src/sfx.c")
    RAW.clear()
    for m2 in re.finditer(r"static\s+const\s+Step\s+(\w+)\s*\[\s*\]\s*=\s*\{.*?\}\s*;", c[s0.end():s1.start()], re.S):
        RAW[m2.group(1)] = m2.group(0)
    region = strip_comments(c[s0.end():s1.start()])
    tables = {}
    for ident, body in re.findall(r"static\s+const\s+Step\s+(\w+)\s*\[\s*\]\s*=\s*\{(.*?)\}\s*;", region, re.S):
        steps = []
        for item in split_top(body):
            mm = re.fullmatch(r"(\w+)\s*(?:\((.*)\))?", item, re.S)
            if not mm:
                raise EditError(f"can't read step '{item}' in {ident}[]")
            kind, args = mm.group(1), split_top(mm.group(2) or "")
            if kind == "END":
                break
            want = {"TONE": 3, "SWEEP": 4, "NOISE": 3, "REST": 1}.get(kind)
            if want is None or len(args) != want:
                raise EditError(f"can't read step '{item}' in {ident}[]")
            if kind == "TONE":
                steps.append({"type": "tone", "hz": num(args[0], "hz"), "vol": num(args[1], "volume"), "frames": num(args[2], "frames")})
            elif kind == "SWEEP":
                steps.append({"type": "sweep", "hz": num(args[0], "hz"), "slide": num(args[1], "slide"),
                              "vol": num(args[2], "volume"), "frames": num(args[3], "frames")})
            elif kind == "NOISE":
                r = args[0].strip()
                rate = RATES.get(r) or (int(r) if r.isdigit() and 1 <= int(r) <= 3 else None)
                if not rate:
                    raise EditError(f"unknown noise rate '{r}' in {ident}[]")
                steps.append({"type": "noise", "rate": RATE_NAMES[rate], "vol": num(args[1], "volume"), "frames": num(args[2], "frames")})
            else:
                steps.append({"type": "rest", "frames": num(args[0], "frames")})
        tables[ident] = steps

    em, nm = EFFECTS_ARR.search(c), NAMES_ARR.search(c)
    if not em or not nm:
        raise EditError("couldn't find effects[] / sfx_names[] in src/sfx.c")
    idents = re.findall(r"\w+", strip_comments(em.group(0)).split("=", 1)[1])
    names = re.findall(r'"([^"]*)"', nm.group(0))
    if len(idents) != len(names):
        raise EditError("effects[] and sfx_names[] have different lengths in src/sfx.c")
    sounds = []
    for ident, name in zip(idents, names):
        if ident not in tables:
            raise EditError(f"effects[] names '{ident}' but there is no table with that name")
        sounds.append({"name": name, "ident": ident, "steps": tables[ident]})
    return {"sounds": sounds, "notes": notes, "refs": references([s["name"] for s in sounds]),
            "uses": plays_when(), "stamp": stamp()}


def plays_when():
    """the 'Plays when' column of the table in SOUND.md, if it's there"""
    try:
        return dict(re.findall(r"^\|\s*`(\w+)`\s*\|\s*([^|]+?)\s*\|", read(os.path.join(ROOT, "SOUND.md")), re.M))
    except OSError:
        return {}


def stamp():
    return f"{os.path.getmtime(SFX_C)}:{os.path.getmtime(SFX_H)}"


def code_files():
    for d in ("src", "inc"):
        for fn in sorted(os.listdir(os.path.join(ROOT, d))):
            if fn.endswith((".c", ".h")):
                yield os.path.join(d, fn)


def references(names):
    """where the game code uses each SFX_ constant (outside the sfx module itself)"""
    refs = {n: [] for n in names}
    for rel in code_files():
        if rel in ("src/sfx.c", "inc/sfx.h"):
            continue
        for i, line in enumerate(read(os.path.join(ROOT, rel)).splitlines(), 1):
            for n in names:
                if re.search(r"\b" + enum_name(n) + r"\b", line):
                    refs[n].append(f"{rel}:{i}")
    return refs


def enum_name(name):
    return "SFX_" + name.upper()


# ------------------------------------------------------------------ write
def wrap(prefix, items, indent, width=116, end=""):
    lines, cur = [], prefix
    for i, it in enumerate(items):
        piece = it + ("," if i < len(items) - 1 else end)
        if cur.strip() and len(cur.split("\n")[-1]) + len(piece) > width and cur != prefix:
            lines.append(cur.rstrip())
            cur = " " * indent
        cur += piece + " "
    lines.append(cur.rstrip())
    return "\n".join(lines)


def validate(sounds, notes):
    seen = set()
    if not sounds:
        raise EditError("there has to be at least one sound")
    for s in sounds:
        n = s.get("name", "")
        if not NAME_RE.match(n):
            raise EditError(f"'{n}': names are lowercase letters, digits and _, starting with a letter")
        if n == "count":
            raise EditError("'count' is taken by SFX_COUNT")
        if n in seen:
            raise EditError(f"two sounds are called '{n}'")
        seen.add(n)
        if not s["steps"]:
            raise EditError(f"'{n}' has no steps")
        for i, st in enumerate(s["steps"], 1):
            where = f"{n}, step {i}"

            def intval(key, lo, hi):
                v = st.get(key)
                if isinstance(v, bool) or not isinstance(v, int) or not lo <= v <= hi:
                    raise EditError(f"{where}: {key} must be a whole number from {lo} to {hi}")

            t = st.get("type")
            if t not in ("tone", "sweep", "noise", "rest"):
                raise EditError(f"{where}: unknown step type")
            intval("frames", 1, 255)
            if t in ("tone", "sweep", "noise"):
                intval("vol", 0, 15)
            if t in ("tone", "sweep"):
                hz = st.get("hz")
                if isinstance(hz, str):
                    if hz not in notes and note_hz(hz) is None:
                        raise EditError(f"{where}: unknown note '{hz}'")
                else:
                    intval("hz", 110, 20000)
            if t == "sweep":
                intval("slide", -2000, 2000)
            if t == "noise" and st.get("rate") not in RATES:
                raise EditError(f"{where}: noise rate must be HISS, MID or RUMBLE")


def make_ident(name, taken):
    ident = name
    while ident in RESERVED or ident in MACROS or ident in taken or NOTE_RE.match(ident.upper()):
        ident += "_"
    return ident


def step_code(st):
    t = st["type"]
    if t == "tone":
        return f"TONE({st['hz']}, {st['vol']}, {st['frames']})"
    if t == "sweep":
        return f"SWEEP({st['hz']}, {st['slide']}, {st['vol']}, {st['frames']})"
    if t == "noise":
        return f"NOISE({st['rate']}, {st['vol']}, {st['frames']})"
    return f"REST({st['frames']})"


def save(payload):
    if payload.get("stamp") != stamp():
        raise EditError("src/sfx.c or inc/sfx.h changed on disk since the editor loaded them. "
                        "Reload the page to pick up those changes (your edits here will be lost), or copy them first.")
    current = parse()
    notes = dict(current["notes"])
    sounds = payload["sounds"]
    validate(sounds, notes)
    old_by_name = {s["name"]: s for s in current["sounds"]}
    renames = {o: n for o, n in (payload.get("renames") or {}).items() if o in old_by_name and o != n}

    # identifiers: keep the existing one for a sound (or the one it was renamed from) when it still fits
    taken, idents = set(), []
    for s in sounds:
        orig = next((o for o, n in renames.items() if n == s["name"]), s["name"])
        old = old_by_name.get(orig)
        if old and old["ident"] not in taken and (old["ident"] == s["name"] or old["ident"].rstrip("_") == s["name"]):
            ident = old["ident"]
        else:
            ident = make_ident(s["name"], taken)
        taken.add(ident)
        idents.append(ident)

    # notes used but not yet #defined get added to the note list
    for s in sounds:
        for st in s["steps"]:
            hz = st.get("hz")
            if isinstance(hz, str) and hz not in notes:
                notes[hz] = note_hz(hz)

    # references in the game code: renamed constants follow, deleted ones must not be in use
    new_names = {s["name"] for s in sounds}
    enum_renames = {enum_name(o): enum_name(n) for o, n in renames.items()}
    edits = {}
    for rel in code_files():
        if rel == "inc/sfx.h":
            continue
        path = os.path.join(ROOT, rel)
        text = read(path)
        new = text
        if enum_renames:
            new = re.sub(r"\b(" + "|".join(map(re.escape, enum_renames)) + r")\b", lambda m: enum_renames[m.group(1)], new)
        if rel != "src/sfx.c":
            for name in old_by_name:
                if name in new_names or name in renames:
                    continue
                for i, line in enumerate(new.splitlines(), 1):
                    if re.search(r"\b" + enum_name(name) + r"\b", line):
                        raise EditError(f"'{name}' is still used by the game at {rel}:{i}. "
                                        f"Remove that sfx_play call first, or keep the sound.")
        if new != text:
            edits[rel] = new
    c = edits.get("src/sfx.c", read(SFX_C))
    for m in re.finditer(r"\bSFX_(\w+)\b", strip_comments(c)):
        if m.group(1) != "COUNT" and m.group(1).lower() not in new_names:
            raise EditError(f"the player in src/sfx.c uses SFX_{m.group(1)}, so '{m.group(1).lower()}' can't be "
                            f"removed or renamed from here")

    # ---- src/sfx.c
    note_lines = "".join(f"#define {n:<4}{v}\n" for n, v in sorted(notes.items(), key=lambda kv: (kv[1], kv[0])))
    m = NOTES_BLOCK.search(c)
    if m:
        c = c[:m.start(2)] + note_lines + c[m.end(2):]
    width = max(len(i) for i in idents) + 2
    old_steps = {s["ident"]: s["steps"] for s in current["sounds"]}
    tables = []
    for s, ident in zip(sounds, idents):
        if ident in RAW and old_steps.get(ident) == s["steps"]:
            tables.append(RAW[ident])
            continue
        prefix = f"static const Step {(ident + '[]').ljust(width)} = {{ "
        tables.append(wrap(prefix, [step_code(st) for st in s["steps"]] + ["END"], len(prefix), end=" };"))
    s0, s1 = SOUNDS_START.search(c), SOUNDS_END.search(c)
    c = c[:s0.end()] + "\n" + "\n".join(tables) + "\n\n" + c[s1.start():]
    c = EFFECTS_ARR.sub(lambda _: wrap("static const Step *const effects[SFX_COUNT] = {\n    ", idents, 4) + "\n};", c, count=1)
    c = NAMES_ARR.sub(lambda _: wrap("const char *const sfx_names[SFX_COUNT] = {\n    ",
                                     [f'"{s["name"]}"' for s in sounds], 4) + "\n};", c, count=1)
    edits["src/sfx.c"] = c

    # ---- inc/sfx.h
    h = read(SFX_H)
    enum = wrap("enum {\n    ", [enum_name(s["name"]) for s in sounds], 4, width=80, end=",") + "\n    SFX_COUNT\n};"
    edits["inc/sfx.h"] = ENUM_BLOCK.sub(lambda _: enum, h, count=1)

    # ---- back up, then write
    ts = time.strftime("%Y%m%d-%H%M%S")
    os.makedirs(BACKUP, exist_ok=True)
    written = []
    for rel, text in edits.items():
        path = os.path.join(ROOT, rel)
        if read(path) == text:
            continue
        written.append(rel)
        shutil.copy2(path, os.path.join(BACKUP, f"{os.path.basename(rel)}.{ts}"))
        tmp = path + ".tmp"
        with open(tmp, "w", encoding="utf-8") as f:
            f.write(text)
        os.replace(tmp, path)
    result = parse()
    result["changed"] = sorted(written)
    return result


# ------------------------------------------------------------------ server
class Handler(BaseHTTPRequestHandler):
    def log_message(self, fmt, *args):
        pass

    def send(self, code, body, ctype="application/json"):
        data = body if isinstance(body, bytes) else json.dumps(body).encode()
        self.send_response(code)
        self.send_header("Content-Type", ctype)
        self.send_header("Content-Length", str(len(data)))
        self.send_header("Cache-Control", "no-store")
        self.end_headers()
        self.wfile.write(data)

    def do_GET(self):
        try:
            if self.path in ("/", "/index.html"):
                with open(HTML, "rb") as f:
                    self.send(200, f.read(), "text/html; charset=utf-8")
            elif self.path == "/api/sounds":
                self.send(200, parse())
            else:
                self.send(404, {"error": "not found"})
        except EditError as e:
            self.send(400, {"error": str(e)})

    def do_POST(self):
        # only accept requests from the editor page itself
        host = self.headers.get("Host", "")
        origin = self.headers.get("Origin")
        if origin and origin.split("://", 1)[-1] != host:
            return self.send(403, {"error": "cross-origin request refused"})
        try:
            body = json.loads(self.rfile.read(int(self.headers.get("Content-Length", 0))) or b"{}")
            if self.path == "/api/save":
                result = save(body)
                print(f"saved: {', '.join(result['changed']) or 'no changes'}")
                self.send(200, result)
            else:
                self.send(404, {"error": "not found"})
        except EditError as e:
            self.send(400, {"error": str(e)})
        except (ValueError, KeyError, TypeError) as e:
            self.send(400, {"error": f"bad request: {e}"})


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--port", type=int, default=8765)
    ap.add_argument("--no-browser", action="store_true")
    ap.add_argument("--check", action="store_true", help="parse src/sfx.c, print it as JSON and exit")
    args = ap.parse_args()
    if args.check:
        print(json.dumps(parse(), indent=1))
        return
    try:
        parse()
    except EditError as e:
        sys.exit(f"sfx_editor: {e}")
    srv = ThreadingHTTPServer(("127.0.0.1", args.port), Handler)
    url = f"http://localhost:{args.port}/"
    print(f"SFX editor running at {url}  (Ctrl+C to stop)")
    if not args.no_browser:
        webbrowser.open(url)
    try:
        srv.serve_forever()
    except KeyboardInterrupt:
        print()


if __name__ == "__main__":
    main()
