#!/usr/bin/env python3
# Server-side session demo. The server keeps the session ("session on;" in the config):
# the browser only holds the webserv_session cookie. The server passes the session in
# SESSION_* variables, and the script changes it with X-Session-Set / X-Session-Destroy
# response headers, which the server applies and does not send to the browser.
import html
import os
import sys
import time
from urllib.parse import parse_qs

method = os.environ.get("REQUEST_METHOD", "GET")
data = {k: v[0] for k, v in parse_qs(os.environ.get("SESSION_DATA", "")).items()}

if method == "POST":
    length = int(os.environ.get("CONTENT_LENGTH") or 0)
    form = parse_qs(sys.stdin.read(length))
    if "logout" in form:
        print("Status: 303 See Other\r\nX-Session-Destroy: 1\r\nLocation: /session/\r\n\r\n", end="")
    else:
        name = form.get("name", [""])[0].strip()[:40] or "stranger"
        color = form.get("color", ["#1f5eff"])[0][:7]
        print("Status: 303 See Other", end="\r\n")
        print(f"X-Session-Set: name={name}", end="\r\n")
        print(f"X-Session-Set: color={color}", end="\r\n")
        print("Location: /session/\r\n\r\n", end="")
    sys.exit(0)

requests = os.environ.get("SESSION_REQUESTS", "1")
created = int(os.environ.get("SESSION_CREATED", time.time()))
name = html.escape(data.get("name", ""))
color = html.escape(data.get("color", "#1f5eff"))
greeting = f"Welcome back, {name}!" if name else "Hello! Tell me your name."

print("Content-Type: text/html; charset=utf-8\r\n\r\n", end="")
print(f"""<!DOCTYPE html>
<html lang="en"><head><meta charset="utf-8"><title>Session</title>
<link rel="stylesheet" href="/style.css"></head>
<body><main class="wrap">
<h1 style="color:{color}">{greeting}</h1>
<p class="lead">This browser has made <strong>{requests}</strong> requests in this session.
The session started {int(time.time()) - created} seconds ago.</p>
<table>
<tr><td>Cookie in your browser</td><td><code>webserv_session={html.escape(os.environ.get("SESSION_ID", "")[:8])}…</code></td></tr>
<tr><td>Kept by the server</td><td><code>{html.escape(os.environ.get("SESSION_DATA", "")) or "(nothing yet)"}</code></td></tr>
</table>
<h2>Store something in the session</h2>
<form method="post" action="/session/index.py">
  <input name="name" placeholder="your name" value="{name}">
  <input name="color" type="color" value="{color}">
  <button type="submit">Save</button>
</form>
<h2>Forget me</h2>
<form method="post" action="/session/index.py"><input type="hidden" name="logout" value="1">
  <button class="danger" type="submit">End session</button></form>
<p>Reload the page to see the counter go up. Open it in a private window to get a new session.</p>
<p><a href="/">Back</a></p>
</main></body></html>""")
