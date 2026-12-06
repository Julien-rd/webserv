#!/usr/bin/env python3
# Takes 3 seconds. The server keeps answering other clients in the meantime.
import time

time.sleep(3)
print("Content-Type: text/plain\r\n\r\nDone after 3 seconds.", end="")
