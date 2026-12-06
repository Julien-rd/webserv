#!/usr/bin/env python3
# Sends the request body back as text/plain (reads until EOF, as CGI/1.1 allows).
import os
import sys

body = sys.stdin.buffer.read()
sys.stdout.write("Content-Type: text/plain\r\n")
sys.stdout.write(f"X-Body-Length: {len(body)}\r\n\r\n")
sys.stdout.flush()
sys.stdout.buffer.write(body)
