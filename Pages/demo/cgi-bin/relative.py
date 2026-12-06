#!/usr/bin/env python3
# Opens "data.txt" with a relative path: works because the CGI runs in its own directory.
with open("data.txt") as f:
    content = f.read()
print("Content-Type: text/plain\r\n\r\n" + content, end="")
