#!/usr/bin/env python3
# Shows what the server passed to the CGI: method, query, body and every variable.
import html
import os
import sys

length = int(os.environ.get("CONTENT_LENGTH") or 0)
body = sys.stdin.buffer.read(length) if length else b""

rows = "".join(
    f"<tr><td>{html.escape(k)}</td><td>{html.escape(v)}</td></tr>"
    for k, v in sorted(os.environ.items())
    if k.isupper() and not k.startswith(("LC_", "PATH=", "_"))
)
print("Content-Type: text/html; charset=utf-8")
print()
print(f"""<!DOCTYPE html>
<html lang="en"><head><meta charset="utf-8"><title>env.py</title>
<link rel="stylesheet" href="/style.css"></head>
<body><main class="wrap">
<h1>env.py</h1>
<p class="lead">{html.escape(os.environ.get("REQUEST_METHOD", ""))} {html.escape(os.environ.get("REQUEST_URI", ""))}
- working directory <code>{html.escape(os.getcwd())}</code></p>
<h2>Body ({len(body)} bytes)</h2>
<pre>{html.escape(body.decode("utf-8", "replace"))}</pre>
<h2>Variables</h2>
<table>{rows}</table>
<p><a href="/cgi.html">Back</a></p>
</main></body></html>""")
