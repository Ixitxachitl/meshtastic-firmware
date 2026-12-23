#!/usr/bin/env python3
"""Makes an unpacked Meshtastic web client connect to the node that serves it."""

import re
import sys
from pathlib import Path


def replace_once(pattern, replacement, text, what):
    text, count = re.subn(pattern, replacement, text)
    if count != 1:
        sys.exit(f"The web client changed: found {what} {count} times, not once.")
    return text


web = Path(sys.argv[1])
connect = Path(sys.argv[2]).read_text()
index = web / "index.html"
html = index.read_text()

entry = re.search(r'<script type="module" crossorigin src="/(index-[\w-]+\.js)"></script>', html)
if not entry:
    sys.exit("The web client changed: index.html has no main script.")
bundle = web / entry[1]

# The screen shown with no radio connected, which offers the most recent one.
ident = r"([\w$]+)"
js = replace_once(
    rf"(recent:{ident},reconnecting:[^{{}}]{{0,80}}?)onReconnect:\(\)=>void {ident}\(\)",
    r"\1onReconnect:(globalThis.connectToThisNode?.(\2,\3),()=>void \3())",
    bundle.read_text(),
    "the reconnect button",
)

# A new name, so no browser reuses its copy of the original.
patched = "node-" + bundle.name
(web / patched).write_text(js)
bundle.unlink()
script = connect.replace("@CLIENT@", "/" + patched)
index.write_text(html.replace(entry[0], f'<script type="module">\n{script}</script>'))
