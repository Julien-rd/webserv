#!/usr/bin/env python3
# Writes forever: the server kills it after 128M of output (MAX_CGI_OUTPUT) and answers 502.
import sys

while True:
    sys.stdout.write("x" * 4096)
