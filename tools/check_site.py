#!/usr/bin/env python3
"""Controllo statico del sito secondo lo standard. Solo libreria standard.

Uso:
  python tools/check_site.py                 # fallisce (exit 1) se ci sono errori
  python tools/check_site.py --report        # solo rapporto, exit 0 (siti esistenti)
  python tools/check_site.py --config percorso/site.config.json
"""
import argparse
import json
import re
import sys
import xml.etree.ElementTree as ET
from html.parser import HTMLParser
from pathlib import Path
from urllib.parse import unquote, urljoin, urlsplit


class Page(HTMLParser):
    def __init__(self):
        super().__init__(convert_charrefs=True)
        self.lang = None
        self.title = ""
        self.metas = {}
        self.canonical = []
        self.hreflang = {}
        self.headings = []
        self.imgs = []
        self.links = []
        self.refs = []
        self.ids = []
        self.jsonld = []
        self.scripts = []
        self.redirect = False
        self._in_title = False
        self._in_jsonld = False
        self._in_svg = 0
        self._buf = []

    def handle_starttag(self, tag, attrs):
        a = {k: (v or "") for k, v in attrs}
        if "id" in a:
            self.ids.append(a["id"])
        if tag == "svg":
            self._in_svg += 1
        if tag == "html":
            self.lang = a.get("lang")
        elif tag == "title" and not self._in_svg:
            self._in_title = True
        elif tag == "meta":
            if a.get("http-equiv", "").lower() == "refresh" and re.match(r"\s*0\s*;", a.get("content", "")):
                self.redirect = True
            key = a.get("name") or a.get("property")
            if key:
                self.metas[key.lower()] = a.get("content", "")
        elif tag == "link":
            rel = a.get("rel", "").lower().split()
            if "canonical" in rel:
                self.canonical.append(a.get("href", ""))
            elif "alternate" in rel and "hreflang" in a:
                self.hreflang[a["hreflang"].lower()] = a.get("href", "")
            if a.get("href") and set(rel) & {"stylesheet", "icon", "preload", "manifest", "apple-touch-icon"}:
                self.refs.append(a["href"])
        elif re.fullmatch(r"h[1-6]", tag):
            self.headings.append(int(tag[1]))
        elif tag == "img":
            self.imgs.append(a)
            if a.get("src"):
                self.refs.append(a["src"])
        elif tag == "source" and a.get("src"):
            self.refs.append(a["src"])
        elif tag == "a":
            self.links.append(a)
            if a.get("href"):
                self.refs.append(a["href"])
        elif tag == "script":
            if a.get("type") == "application/ld+json":
                self._in_jsonld = True
                self._buf = []
            elif a.get("src"):
                self.refs.append(a["src"])
                self.scripts.append(a)

    def handle_endtag(self, tag):
        if tag == "svg" and self._in_svg:
            self._in_svg -= 1
        elif tag == "title":
            self._in_title = False
        elif tag == "script" and self._in_jsonld:
            self._in_jsonld = False
            self.jsonld.append("".join(self._buf))

    def handle_data(self, data):
        if self._in_title:
            self.title += data
        if self._in_jsonld:
            self._buf.append(data)


def page_url(base, rel):
    if rel == "index.html":
        return base
    if rel.endswith("/index.html"):
        return base + rel[: -len("index.html")]
    return base + rel


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--config", default="site.config.json")
    ap.add_argument("--report", action="store_true")
    args = ap.parse_args()

    cfg_path = Path(args.config).resolve()
    cfg = json.loads(cfg_path.read_text(encoding="utf-8"))
    root = (cfg_path.parent / cfg["siteDir"]).resolve()
    base = cfg["baseUrl"].rstrip("/") + "/"
    base_path = urlsplit(base).path
    errors, warnings = [], []

    if not root.is_dir():
        print(f"ERRORE: cartella del sito non trovata: {root}")
        return 1

    pages = {}
    for f in sorted(root.rglob("*.html")):
        rel = f.relative_to(root).as_posix()
        if re.fullmatch(r"google[0-9a-f]+\.html", rel):
            continue  # file di verifica Search Console
        p = Page()
        p.feed(f.read_text(encoding="utf-8"))
        pages[rel] = (f, p)

    if "index.html" not in pages:
        errors.append("manca index.html nella radice del sito")
    if "404.html" not in pages:
        warnings.append("manca 404.html")

    indexable = {}
    titles, descriptions = {}, {}
    for rel, (f, p) in pages.items():
        def err(msg, rel=rel):
            errors.append(f"{rel}: {msg}")

        def warn(msg, rel=rel):
            warnings.append(f"{rel}: {msg}")

        noindex = "noindex" in p.metas.get("robots", "").lower()
        is_404 = rel == "404.html"
        if p.redirect:  # pagina di reindirizzamento (§13): non indicizzabile, non in sitemap
            if len(p.canonical) != 1 or not p.canonical[0].startswith("https://"):
                err("redirect senza canonical assoluto verso il nuovo URL")
            if not p.links:
                err("redirect senza link visibile")
            continue
        if not p.lang:
            err("manca <html lang>")
        if not p.title.strip():
            err("manca <title>")
        if "viewport" not in p.metas:
            err("manca meta viewport")
        if p.headings.count(1) != 1:
            err(f"servono esattamente un <h1>, trovati {p.headings.count(1)}")
        for prev, cur in zip(p.headings, p.headings[1:]):
            if cur > prev + 1:
                warn(f"salto di heading h{prev} -> h{cur}")
        dup = sorted({i for i in p.ids if p.ids.count(i) > 1})
        if dup:
            err(f"id duplicati: {', '.join(dup)}")
        for img in p.imgs:
            src = img.get("src", "?")
            if "alt" not in img:
                err(f"img senza alt: {src}")
            if not (img.get("width") and img.get("height")):
                err(f"img senza width/height: {src}")
        for a in p.links:
            if a.get("target") == "_blank" and "noopener" not in a.get("rel", ""):
                warn(f"target=_blank senza rel=noopener: {a.get('href')}")
        for s in p.scripts:
            blocking = not ({"defer", "async"} & set(s)) and s.get("type") != "module"
            if blocking and not s["src"].endswith("theme-init.js"):
                warn(f"script bloccante: {s['src']}")
        for raw in p.jsonld:
            try:
                json.loads(raw)
            except json.JSONDecodeError as e:
                err(f"JSON-LD non valido: {e}")

        # link e asset interni
        here = page_url(base, rel)
        for ref in p.refs:
            if ref.startswith(("#", "mailto:", "tel:", "data:", "javascript:")):
                continue
            target = urlsplit(urljoin(here, ref))
            if target.netloc != urlsplit(base).netloc:
                continue
            if not target.path.startswith(base_path):
                if not urlsplit(ref).netloc:
                    err(f"percorso fuori dal sito (base path {base_path}): {ref}")
                continue
            local = root / unquote(target.path[len(base_path):])
            if local.is_dir():
                local = local / "index.html"
            if not local.is_file():
                err(f"riferimento interno inesistente: {ref}")

        if noindex or is_404:
            continue
        indexable[here] = (rel, p)
        desc = p.metas.get("description", "").strip()
        if not desc:
            err("manca meta description")
        titles.setdefault(p.title.strip(), []).append(rel)
        if desc:
            descriptions.setdefault(desc, []).append(rel)
        if len(p.canonical) != 1:
            err(f"serve un solo canonical, trovati {len(p.canonical)}")
        elif not p.canonical[0].startswith(base):
            err(f"canonical non assoluto o fuori da baseUrl: {p.canonical[0]}")
        elif p.canonical[0] != here:
            warn(f"canonical diverso dall'URL della pagina: {p.canonical[0]}")
        for key in ("og:title", "og:description", "og:url", "og:image", "twitter:card"):
            if not p.metas.get(key):
                warn(f"manca {key}")
        for key in ("og:url", "og:image", "twitter:image"):
            value = p.metas.get(key)
            if value and not value.startswith("https://"):
                err(f"{key} deve essere un URL https assoluto")

    for label, table in (("title", titles), ("description", descriptions)):
        for value, where in table.items():
            if len(where) > 1:
                warnings.append(f"{label} duplicato in: {', '.join(where)}")

    # reciprocità hreflang
    for url, (rel, p) in indexable.items():
        if not p.hreflang:
            continue
        if url not in p.hreflang.values():
            errors.append(f"{rel}: hreflang senza riferimento a se stessa")
        for code, other in p.hreflang.items():
            if other not in indexable:
                errors.append(f"{rel}: hreflang {code} punta a pagina non indicizzabile: {other}")
            elif url not in indexable[other][1].hreflang.values():
                errors.append(f"{rel}: hreflang non reciproco con {other}")

    sitemap = root / "sitemap.xml"
    if not sitemap.is_file():
        errors.append("manca sitemap.xml")
    else:
        try:
            tree = ET.parse(sitemap)
            ns = {"s": "http://www.sitemaps.org/schemas/sitemap/0.9"}
            locs = [(e.text or "").strip() for e in tree.findall("s:url/s:loc", ns)]
            for loc in locs:
                if loc not in indexable:
                    errors.append(f"sitemap.xml: URL senza pagina indicizzabile: {loc}")
            for url in indexable:
                if url not in locs:
                    errors.append(f"sitemap.xml: pagina mancante: {url}")
        except ET.ParseError as e:
            errors.append(f"sitemap.xml non valido: {e}")

    # segnaposto rimasti
    for f in root.rglob("*"):
        if f.suffix.lower() in {".html", ".xml", ".txt", ".json"} and f.is_file():
            found = sorted(set(re.findall(r"\{\{[A-Z0-9_]+\}\}", f.read_text(encoding="utf-8"))))
            if found:
                errors.append(f"{f.relative_to(root).as_posix()}: segnaposto: {', '.join(found)}")

    for w in warnings:
        print(f"AVVISO  {w}")
    for e in errors:
        print(f"ERRORE  {e}")
    print(f"\n{len(pages)} pagine, {len(errors)} errori, {len(warnings)} avvisi")
    return 0 if args.report or not errors else 1


if __name__ == "__main__":
    sys.exit(main())
