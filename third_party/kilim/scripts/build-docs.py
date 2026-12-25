#!/usr/bin/env python3
"""Builds the documentation site (kilim.tuntii.com) into _site/.

The guides are the Markdown files in docs/, plus ROADMAP.md and CHANGELOG.md;
the API reference comes from `iyi doc --json`. Needs Python 3 with the
`markdown` and `pygments` packages, and iyi on PATH (or --api FILE).

    python3 scripts/build-docs.py [--out _site] [--api api.json] [--shots DIR]
"""

import argparse
import html
import json
import os
import re
import shutil
import struct
import subprocess
import sys
import zlib

import markdown

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
REPO = "https://github.com/Tuntii/kilim"

# (section, [(source relative to ROOT, output page, title)])
NAV = [
    ("Getting started", [
        ("docs/index.md", "index.html", "Overview"),
        ("docs/quick-start.md", "quick-start.html", "Quick start"),
        ("docs/installation.md", "installation.html", "Installation"),
        ("docs/tutorial.md", "tutorial.html", "Tutorial: a notes app"),
        ("docs/examples.md", "examples.html", "Examples"),
    ]),
    ("Guides", [
        ("docs/layout.md", "layout.html", "Layout"),
        ("docs/widgets.md", "widgets.html", "Widgets"),
        ("docs/text.md", "text.html", "Text and fonts"),
        ("docs/windows.md", "windows.html", "Windows, timers and threads"),
        ("docs/drag-and-drop.md", "drag-and-drop.html", "Drag and drop"),
        ("docs/theming.md", "theming.html", "Theming"),
        ("docs/styling.md", "styling.html", "Styling with stylesheets"),
        ("docs/images.md", "images.html", "Images"),
        ("docs/custom-widgets.md", "custom-widgets.html", "Custom widgets"),
        ("docs/platforms.md", "platforms.html", "Platforms and performance"),
        ("docs/telemetry.md", "telemetry.html", "Error reports"),
    ]),
    ("Project", [
        ("ROADMAP.md", "roadmap.html", "Roadmap"),
        ("CHANGELOG.md", "changelog.html", "Changelog"),
        ("docs/contributing.md", "contributing.html", "Contributing"),
    ]),
]
PAGES = {src: (out, title) for _, items in NAV for src, out, title in items}

# Pages whose iyi code blocks are copied from these files: the build fails if one no
# longer is. Import lines are left out of the comparison (inside the repo they differ).
CODE_FROM = {"docs/tutorial.md": ["examples/notes_app.iyi", "examples/notes.iyi", "examples/notes_check.iyi"]}

# The search index: {"t": title, "u": url, "x": text}, written as search.json.
INDEX = []

# Screenshots made by examples/docs_shots.iyi: name -> (width, height) in pixels, 2x.
SHOTS = {}
SHOT_MARK = re.compile(r"^<!-- shot: ([\w-]+) \| (.+?) -->$", re.M)

# API modules by group; anything not named lands in "Internals".
API_GROUPS = [
    ("Facade", ["kilim"]),
    ("Widgets", ["kilim/label", "kilim/button", "kilim/checkbox", "kilim/textbox", "kilim/number_field", "kilim/color_field", "kilim/read_field", "kilim/text_area",
                 "kilim/dropdown", "kilim/list_view", "kilim/markdown_view", "kilim/scroll", "kilim/box", "kilim/image_view",
                 "kilim/split_pane", "kilim/form", "kilim/dialog"]),
    ("Core", ["kilim/widget", "kilim/ui", "kilim/canvas", "kilim/event", "kilim/geom", "kilim/theme",
              "kilim/image", "kilim/inbox", "kilim/timers", "kilim/clipboard", "kilim/testing"]),
    ("Windows", ["kilim/file_dialog", "kilim/win_window", "kilim/mac_window", "kilim/x11_window"]),
]


def version():
    s = open(os.path.join(ROOT, "docs/quick-start.md"), encoding="utf-8").read()
    m = re.search(r"github\.com/tuntii/kilim (v[0-9.]+)", s)
    return m.group(1) if m else ""


def bmp_to_png(src, dst):
    """A 32-bit BMP (kilim's screenshots) as an RGB PNG; returns (width, height)."""
    b = open(src, "rb").read()
    off, = struct.unpack_from("<I", b, 10)
    w, h, _, bpp = struct.unpack_from("<iihH", b, 18)
    if bpp != 32:
        raise ValueError("%s: %d bits per pixel, want 32" % (src, bpp))
    top_down = h < 0
    h = abs(h)
    raw = bytearray()
    for y in range(h):
        row = y if top_down else h - 1 - y
        px = b[off + row * w * 4: off + (row + 1) * w * 4]
        raw.append(0)
        rgb = bytearray(w * 3)
        rgb[0::3] = px[2::4]
        rgb[1::3] = px[1::4]
        rgb[2::3] = px[0::4]
        raw += rgb

    def chunk(kind, data):
        return struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data) & 0xFFFFFFFF)

    png = b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 2, 0, 0, 0))
    png += chunk(b"IDAT", zlib.compress(bytes(raw), 9)) + chunk(b"IEND", b"")
    open(dst, "wb").write(png)
    return w, h


def convert_shots(shots_dir, out_dir):
    os.makedirs(os.path.join(out_dir, "shots"), exist_ok=True)
    for f in sorted(os.listdir(shots_dir)):
        if f.endswith(".bmp"):
            size = bmp_to_png(os.path.join(shots_dir, f), os.path.join(out_dir, "shots", f[:-4] + ".png"))
            if f.endswith("-light.bmp"):
                SHOTS[f[:-len("-light.bmp")]] = size


def shot_html(m):
    """A screenshot in the reader's light or dark scheme, shown at 1x; nothing if it was not made."""
    name, alt = m.group(1), html.escape(m.group(2))
    if name not in SHOTS:
        return ""
    w, h = SHOTS[name]
    return ('<figure class="shot"><picture><source srcset="shots/%s-dark.png" media="(prefers-color-scheme: dark)">'
            '<img src="shots/%s-light.png" alt="%s" width="%d" height="%d" loading="lazy"></picture>'
            '<figcaption>%s</figcaption></figure>' % (name, name, alt, w // 2, h // 2, alt))


def check_code(src, text):
    sources = "".join(open(os.path.join(ROOT, f), encoding="utf-8").read() for f in CODE_FROM[src])
    for block in re.findall(r"^```iyi\n(.*?)^```", text, flags=re.M | re.S):
        code = "".join(l for l in block.splitlines(True) if not l.startswith("import ")).strip("\n")
        if code and code not in sources:
            sys.exit("%s: a code block is not in %s any more:\n%s" % (src, ", ".join(CODE_FROM[src]), code[:300]))


def md(text):
    text = re.sub(r"^```iyi\b", "```crystal", text, flags=re.M)  # Pygments reads iyi as Crystal
    text = SHOT_MARK.sub(shot_html, text)
    conv = markdown.Markdown(extensions=["fenced_code", "tables", "toc", "codehilite"], extension_configs={
        "toc": {"permalink": "#", "toc_depth": "2-3"},
        "codehilite": {"css_class": "hl", "guess_lang": False},
    })
    body = conv.convert(text)
    return body, conv.toc_tokens


def rewrite_links(body, src, prefix):
    """Links between pages become .html; links to other repo files go to GitHub."""
    base = os.path.dirname(src)

    def fix(m):
        url = m.group(1)
        if re.match(r"^([a-z]+:|#|/)", url):
            return m.group(0)
        if url.startswith("api/"):
            return 'href="%s%s"' % (prefix, url)
        path, _, frag = url.partition("#")
        target = os.path.normpath(os.path.join(base, path)).replace("\\", "/")
        if target in PAGES:
            new = prefix + PAGES[target][0]
        elif target == "README.md":
            new = REPO + "#readme"
        else:
            new = "%s/blob/master/%s" % (REPO, target)
        return 'href="%s%s"' % (new, "#" + frag if frag else "")

    return re.sub(r'href="([^"]+)"', fix, body)


def copy_pictures(body, src, out_dir):
    """Pictures under assets/ are copied to img/, next to the pages."""
    def fix(m):
        path = os.path.normpath(os.path.join(ROOT, os.path.dirname(src), m.group(2)))
        os.makedirs(os.path.join(out_dir, "img"), exist_ok=True)
        shutil.copy(path, os.path.join(out_dir, "img"))
        return '%s="img/%s"' % (m.group(1), os.path.basename(path))

    return re.sub(r'\b(src|srcset)="((?:\.\./)*assets/[^"]+)"', fix, body)


def toc_html(tokens):
    items = []
    for t in tokens:
        for h in [t] + t.get("children", []):
            if h["level"] in (2, 3):
                items.append('<li class="l%d"><a href="#%s">%s</a></li>' % (h["level"], h["id"], h["name"]))
    return '<nav class="toc"><p>On this page</p><ul>%s</ul></nav>' % "".join(items) if len(items) > 1 else ""


def plain(s):
    return html.unescape(re.sub(r"<[^>]+>", " ", s)).replace("#", " ").split()


def index_page(title, out, body):
    """One entry per page and per h2/h3 section, with the start of its text."""
    parts = re.split(r'<h([23]) id="([^"]+)">(.*?)</h\1>', body)
    INDEX.append({"t": title, "u": out, "x": " ".join(plain(parts[0]))[:160]})
    for i in range(1, len(parts), 4):
        head = " ".join(plain(parts[i + 2]))
        INDEX.append({"t": "%s › %s" % (title, head), "u": "%s#%s" % (out, parts[i + 1]),
                      "x": " ".join(plain(parts[i + 3]))[:160]})


def nav_html(current, prefix, api_modules):
    out = []
    for section, items in NAV:
        out.append("<p>%s</p><ul>" % section)
        for _, page, title in items:
            cls = ' class="here"' if page == current else ""
            out.append('<li><a%s href="%s%s">%s</a></li>' % (cls, prefix, page, title))
        out.append("</ul>")
    out.append("<p>API reference</p><ul>")
    cls = ' class="here"' if current == "api/index.html" else ""
    out.append('<li><a%s href="%sapi/index.html">All modules</a></li>' % (cls, prefix))
    for group, mods in API_GROUPS[:2]:
        for m in mods:
            if m in api_modules:
                page = "api/%s.html" % slug(m)
                cls = ' class="here"' if page == current else ""
                out.append('<li><a%s href="%s%s"><code>%s</code></a></li>' % (cls, prefix, page, m))
    out.append("</ul>")
    return "".join(out)


def slug(module):
    return module.replace("/", "-")


def page(title, body, current, prefix, api_modules, toc=""):
    tpl = open(os.path.join(ROOT, "docs/site/template.html"), encoding="utf-8").read()
    return (tpl.replace("{{title}}", html.escape(title))
               .replace("{{prefix}}", prefix)
               .replace("{{version}}", version())
               .replace("{{nav}}", nav_html(current, prefix, api_modules))
               .replace("{{toc}}", toc)
               .replace("{{body}}", body))


def write(out_dir, rel, text):
    path = os.path.join(out_dir, rel)
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, "w", encoding="utf-8", newline="\n") as f:
        f.write(text)


def doc_html(doc):
    """A doc comment: plain prose with `code`, so inline Markdown is enough."""
    if not doc:
        return ""
    return markdown.markdown(doc)


def api_pages(out_dir, api, api_modules):
    mods = {m["module"]: m["api"] for m in api["modules"] if m["module"].startswith("kilim")}
    grouped = []
    named = set()
    for group, names in API_GROUPS:
        grouped.append((group, [n for n in names if n in mods]))
        named.update(names)
    grouped.append(("Internals", sorted(n for n in mods if n not in named)))

    idx = ["<h1>API reference</h1>",
           "<p>Every public module, type and method of kilim %s, with the doc comments from the source "
           "(<code>iyi doc --json</code>). Builders for everyday use are in <a href=\"kilim.html\"><code>kilim</code></a>; "
           "the guides explain how the pieces fit.</p>" % html.escape(version())]
    for group, names in grouped:
        idx.append("<h2>%s</h2><ul class=\"modlist\">" % group)
        for n in names:
            first = ", ".join(t["name"] for t in mods[n]["types"] if t.get("visibility") == "pub")
            idx.append('<li><a href="%s.html"><code>%s</code></a> <span>%s</span></li>' % (slug(n), n, html.escape(first)))
        idx.append("</ul>")
    write(out_dir, "api/index.html", page("API reference", "\n".join(idx), "api/index.html", "../", api_modules))

    for n, a in mods.items():
        parts = ['<h1><code>%s</code></h1>' % n,
                 '<p class="import"><code>import github.com/tuntii/kilim%s</code></p>' % ("" if n == "kilim" else "/" + n),
                 '<p><a href="%s/blob/master/%s.iyi">Source</a></p>' % (REPO, n)]
        toc = []
        page_url = "api/%s.html" % slug(n)
        INDEX.append({"t": n, "u": page_url, "x": "module"})
        if a["functions"]:
            parts.append('<h2 id="functions">Functions</h2>')
            toc.append(("functions", "Functions"))
            for f in sorted(a["functions"], key=lambda f: f["name"]):
                parts.append(member(f, n, None, page_url))
        for t in sorted(a["types"], key=lambda t: t["name"]):
            if t.get("visibility") != "pub":
                continue
            tid = "type-" + t["name"]
            toc.append((tid, t["name"]))
            parts.append('<h2 id="%s"><span class="kind">%s</span> %s</h2>' % (tid, html.escape(t["kind"]), t["name"]))
            parts.append(doc_html(t.get("doc")))
            INDEX.append({"t": t["name"], "u": "%s#%s" % (page_url, tid), "x": "%s in %s" % (t["kind"], n)})
            for m in sorted(t.get("methods", []), key=lambda m: (m["name"] != "initialize", m["name"])):
                parts.append(member(m, n, t["name"], page_url))
        toc_block = ('<nav class="toc"><p>On this page</p><ul>%s</ul></nav>' %
                     "".join('<li class="l2"><a href="#%s">%s</a></li>' % (i, html.escape(t)) for i, t in toc)) if len(toc) > 1 else ""
        write(out_dir, "api/%s.html" % slug(n), page(n, "\n".join(parts), "api/%s.html" % slug(n), "../", api_modules, toc_block))


def member(m, module, owner, page_url):
    sig = m.get("rendered") or m["name"]
    mid = "m-%s-%s" % (owner or "fn", re.sub(r"[^A-Za-z0-9_]", lambda c: "_%x" % ord(c.group()), m["name"]))
    name = m["name"] if owner is None else "%s#%s" % (owner, m["name"])
    INDEX.append({"t": name, "u": "%s#%s" % (page_url, mid), "x": (m.get("doc") or sig).split("\n")[0][:160]})
    return '<div class="member" id="%s"><pre class="sig"><code>%s</code></pre>%s</div>' % (
        mid, html.escape(sig), doc_html(m.get("doc")))


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--out", default=os.path.join(ROOT, "_site"))
    ap.add_argument("--api", help="iyi doc --json output; run iyi when left out")
    ap.add_argument("--shots", help="folder of examples/docs_shots.iyi's BMPs; pages show no screenshots without it")
    args = ap.parse_args()

    if args.api:
        api = json.load(open(args.api, encoding="utf-8"))
    else:
        api = json.loads(subprocess.run(["iyi", "doc", "--json"], cwd=ROOT, check=True,
                                        capture_output=True, text=True).stdout)
    api_modules = {m["module"] for m in api["modules"]}

    if os.path.isdir(args.out):
        shutil.rmtree(args.out)
    os.makedirs(args.out)

    if args.shots:
        convert_shots(args.shots, args.out)

    for src, (out, title) in PAGES.items():
        text = open(os.path.join(ROOT, src), encoding="utf-8").read()
        if src in CODE_FROM:
            check_code(src, text)
        body, tokens = md(text)
        body = copy_pictures(rewrite_links(body, src, ""), src, args.out)
        index_page(title, out, body)
        write(args.out, out, page(title, body, out, "", api_modules, toc_html(tokens)))

    api_pages(args.out, api, api_modules)

    write(args.out, "search.json", json.dumps(INDEX, ensure_ascii=False, separators=(",", ":")))
    shutil.copy(os.path.join(ROOT, "docs/site/style.css"), os.path.join(args.out, "style.css"))
    shutil.copy(os.path.join(ROOT, "docs/site/search.js"), os.path.join(args.out, "search.js"))
    shutil.copy(os.path.join(ROOT, "assets/logo.svg"), os.path.join(args.out, "logo.svg"))
    write(args.out, "404.html", page("Not found", "<h1>Not found</h1><p>No page here. Start from the "
                                     '<a href="/">overview</a>.</p>', "", "/", api_modules))
    print("built %d pages into %s" % (len(PAGES) + len(api_modules), args.out))


if __name__ == "__main__":
    sys.exit(main())
