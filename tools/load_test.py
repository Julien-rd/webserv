#!/usr/bin/env python3
"""Benchmark like `siege -b`: N clients request one URL in a loop, with no delay.

    python3 tools/load_test.py http://127.0.0.1:8080/empty.html -c 100 -t 30
    python3 tools/load_test.py http://127.0.0.1:8080/empty.html --close    # new connection per request

It reports availability (the evaluation sheet wants > 99.5 %) and, with --pid, the
server's memory before and after (it should not keep growing).
"""
import argparse
import asyncio
import time
from urllib.parse import urlsplit


async def one_client(host, port, path, keep_alive, deadline, stats):
    reader = writer = None
    request = (f"GET {path} HTTP/1.1\r\nHost: {host}:{port}\r\n"
               f"Connection: {'keep-alive' if keep_alive else 'close'}\r\n\r\n").encode()
    while time.monotonic() < deadline:
        try:
            if writer is None:
                reader, writer = await asyncio.wait_for(asyncio.open_connection(host, port), 5)
            writer.write(request)
            await writer.drain()
            head = await asyncio.wait_for(reader.readuntil(b"\r\n\r\n"), 10)
            status = int(head.split(b" ", 2)[1])
            length = 0
            for line in head.split(b"\r\n"):
                if line.lower().startswith(b"content-length:"):
                    length = int(line.split(b":")[1])
            if length:
                await asyncio.wait_for(reader.readexactly(length), 10)
            stats["ok" if status < 500 else "failed"] += 1
            if not keep_alive or b"connection: close" in head.lower():
                writer.close()
                writer = None
        except Exception:
            stats["failed"] += 1
            if writer is not None:
                writer.close()
            writer = None
    if writer is not None:
        writer.close()


def rss_kb(pid):
    with open(f"/proc/{pid}/status") as f:
        for line in f:
            if line.startswith("VmRSS:"):
                return int(line.split()[1])
    return 0


async def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("url")
    parser.add_argument("-c", "--concurrency", type=int, default=50)
    parser.add_argument("-t", "--time", type=float, default=15, help="seconds")
    parser.add_argument("--close", action="store_true", help="one connection per request")
    parser.add_argument("--pid", type=int, help="server pid, to print its memory use")
    args = parser.parse_args()

    url = urlsplit(args.url)
    host, port = url.hostname, url.port or 80
    path = (url.path or "/") + (f"?{url.query}" if url.query else "")
    stats = {"ok": 0, "failed": 0}
    if args.pid:
        print(f"server memory before: {rss_kb(args.pid)} kB")
    start = time.monotonic()
    deadline = start + args.time
    await asyncio.gather(*(one_client(host, port, path, not args.close, deadline, stats)
                           for _ in range(args.concurrency)))
    elapsed = time.monotonic() - start
    total = stats["ok"] + stats["failed"]
    print(f"transactions:  {total} in {elapsed:.1f} s ({total / elapsed:.0f}/s), "
          f"{args.concurrency} clients, {'close' if args.close else 'keep-alive'}")
    print(f"failed:        {stats['failed']}")
    print(f"availability:  {100.0 * stats['ok'] / total if total else 0:.2f} %")
    if args.pid:
        print(f"server memory after:  {rss_kb(args.pid)} kB")


if __name__ == "__main__":
    asyncio.run(main())
