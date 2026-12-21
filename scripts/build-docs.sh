#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0
# Render repository Markdown documentation into a static HTML site.
set -euo pipefail
root=$(cd "$(dirname "$0")/.." && pwd)
out="${1:-$root/build/docs}"
mkdir -p "$out"
python3 - "$root" "$out" <<'PY'
import html, re, sys
from pathlib import Path

root = Path(sys.argv[1])
out = Path(sys.argv[2])
pages = [
    ("README.md", "IronOS"),
    ("Documentation/sdk.md", "SDK"),
    ("Documentation/kernel-services.md", "Kernel services"),
    ("Documentation/architecture.md", "Architecture"),
    ("Documentation/scheduler.md", "Scheduler"),
]

def inline(text):
    text = html.escape(text)
    text = re.sub(r'`([^`]+)`', r'<code>\1</code>', text)
    text = re.sub(r'\[([^\]]+)\]\(([^)]+)\)', r'<a href="\2">\1</a>', text)
    text = re.sub(r'\*\*([^*]+)\*\*', r'<strong>\1</strong>', text)
    return text

def convert(md, title):
    parts = [f'<!doctype html><html lang="en"><head><meta charset="utf-8">'
             f'<meta name="viewport" content="width=device-width,initial-scale=1">'
             f'<title>{html.escape(title)} - IronOS docs</title>'
             '<style>body{font:16px/1.6 system-ui,sans-serif;max-width:920px;margin:2rem auto;padding:0 1rem;color:#1f2328}'
             'pre{background:#f6f8fa;padding:1rem;overflow:auto;border-radius:6px}'
             'code{background:#f6f8fa;padding:.1rem .3rem;border-radius:4px}'
             'h1,h2,h3{line-height:1.25}a{color:#0969da}</style></head><body>'
             '<nav><a href="index.html">IronOS</a> · <a href="sdk.html">SDK</a> · '
             '<a href="kernel-services.html">Kernel services</a> · '
             '<a href="architecture.html">Architecture</a> · '
             '<a href="archive/index.html">Patches</a></nav><hr>']
    in_code = False
    in_list = False
    paragraph = []
    def flush_para():
        if paragraph:
            parts.append('<p>' + inline(' '.join(paragraph)) + '</p>')
            paragraph.clear()
    for line in md.splitlines():
        if line.startswith('```'):
            flush_para()
            if in_code:
                parts.append('</code></pre>')
            else:
                parts.append('<pre><code>')
            in_code = not in_code
            continue
        if in_code:
            parts.append(html.escape(line) + '\n')
            continue
        if line.startswith('# ') or line.startswith('## ') or line.startswith('### '):
            flush_para()
            if in_list:
                parts.append('</ul>'); in_list = False
            m = re.match(r'(#+) (.*)', line)
            n = len(m.group(1))
            parts.append(f'<h{n}>{inline(m.group(2))}</h{n}>')
        elif re.match(r'^[-*] ', line):
            flush_para()
            if not in_list:
                parts.append('<ul>'); in_list = True
            parts.append('<li>' + inline(line[2:]) + '</li>')
        elif not line.strip():
            flush_para()
            if in_list:
                parts.append('</ul>'); in_list = False
        else:
            paragraph.append(line.strip())
    flush_para()
    if in_list:
        parts.append('</ul>')
    parts.append('</body></html>')
    return ''.join(parts)

for i, (rel, title) in enumerate(pages):
    p = root / rel
    if not p.exists():
        continue
    name = 'index.html' if i == 0 else p.stem + '.html'
    (out / name).write_text(convert(p.read_text(), title), encoding='utf-8')
print(f'docs: wrote {len(list(out.glob("*.html")))} pages to {out}')
PY
