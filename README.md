*This project has been created as part of the 42 curriculum by jel-ghna, eprottung, jromann.*

# webserv

An HTTP/1.1 server written from scratch in C++98. One process and one `epoll` loop serve
every client without blocking. It serves static sites and runs CGI scripts (Python, PHP, shell,
or any interpreter). It also handles uploads, deletions, virtual hosts and server-side
sessions, all configured through an nginx-style file.

## Description

webserv is the 42 *webserv* project: understand what a web server does by writing one,
with nothing but sockets, `epoll`, `fork`/`execve` and the C++98 standard library.

| | |
|---|---|
| **Multiplexing** | one `epoll` instance, level-triggered, one `epoll_wait` in the main loop. Listening sockets, clients and CGI pipes are all non-blocking and all go through it. At most one `recv` **or** one `send` per client per wakeup. |
| **HTTP/1.1** | keep-alive and pipelining, `Content-Length` and `chunked` bodies, `Expect: 100-continue`, absolute-form URIs, percent-decoding, `Host` required, size limits on every part of a request (414, 431, 413), 408 for clients that stop mid-request. Status codes and reason phrases follow RFC 9110. |
| **Methods** | `GET`, `POST`, `DELETE`. Other known methods get 405 with an `Allow` header, unknown ones 501. |
| **Configuration** | several servers, several `listen` addresses each, virtual hosts by `server_name`, locations matched by longest prefix, `root` / `alias`, `index`, `autoindex`, `return` redirects, `allow_methods`, `error_page`, `client_max_body_size` in bytes/K/M/G. Errors name the line. `./webserv -t` checks a file and prints it. |
| **Static files** | MIME types, directory listing, custom error pages, `Cache-Control: no-cache` so changes show at once. |
| **Uploads** | `upload_store`: `multipart/form-data` (browser forms) or a raw body, 201 Created with a `Location`. Files are never overwritten. `DELETE` removes them. |
| **CGI** | any extension → interpreter (`cgi_config .py /usr/bin/python3;`), CGI/1.1 environment, the body on stdin (un-chunked), output read until EOF, the script's own `Status` and headers passed on. The script runs in its own directory. Timeout → 504, failure or more than 128M of output → 502. |
| **Sessions (bonus)** | `session on;` keeps a session per browser on the server (`webserv_session` cookie, 30 min). CGIs read it from `SESSION_*` variables and change it with `X-Session-Set` / `X-Session-Destroy` response headers. |
| **Robustness** | no crash on any input, no leaks (valgrind, ASan/UBSan clean), no zombie CGIs, Ctrl-C shuts down cleanly. A slow CGI never blocks other clients. |

## Instructions

Linux is required (`epoll`), plus a C++ compiler. The demo CGIs need `python3`, and
`php-cgi` for the PHP one.

```sh
make            # ./webserv; also: make clean, make fclean, make re
./webserv       # uses config/default.conf
```

Run it from the repository root: paths in the configuration files are relative to the
directory webserv is started in. Then open:

| URL | |
|---|---|
| <http://localhost:8080/> | the demo site, with a page for every feature |
| <http://example.localhost:8080/> | another server on the same port, chosen by the `Host` header |
| <http://localhost:8081/> | a second website on another port |

```text
./webserv [-t] [config_file] [--log-level=debug|info|warning|error]

  config_file   default: config/default.conf
  -t            check the configuration, print it as webserv understood it, and exit
```

| Configuration | |
|---|---|
| `config/default.conf` | the evaluation setup: demo site, virtual hosts, second port, every directive in use |
| `config/passwordmanager.conf` | the team's PasswordManager app (Python CGIs, login sessions) on port 7070 |
| `config/invalid/*.conf` | configurations webserv must refuse (same port twice, syntax errors, ...) |
| `tools/testers/42-intra/tester.conf` | for the tester attached to the evaluation scale |

### Testing

```sh
tools/eval_test.sh            # the evaluation sheet as 128 curl checks (server must be running)
python3 tools/load_test.py http://127.0.0.1:8080/empty.html -c 100 -t 30    # like siege -b
make runval                   # under valgrind; CONFIG=... to pick another file
```

`tools/README.md` lists every tool. `tools/EVAL_CHECKLIST.md` is the run-sheet for the
defense: what to show in the browser, siege, valgrind, and where the code answers each
question of the evaluation sheet.

## Configuration

nginx-like: `directive arguments;`, blocks in `{ }`, `#` starts a comment.

```nginx
client_timeout 60;

server {
    listen      8080;                       # or 127.0.0.1:8080, localhost:8080, *:8080
    server_name example.com www.example.com;
    root        www/example;
    error_page  404 www/errors/404.html;
    allow_methods GET;                      # default for every location below

    location /uploads/ {
        allow_methods GET POST DELETE;
        upload_store  www/example/uploads;
        client_max_body_size 20M;
        autoindex on;
    }

    location /cgi-bin/ {
        allow_methods GET POST;
        cgi_config .py  /usr/bin/python3;
        cgi_config .php /usr/bin/php-cgi;
    }

    location /old/ {
        return 301 /new/;
    }
}
```

**Global** (outside `server`)

| Directive | Default | |
|---|---|---|
| `log_level debug\|info\|warning\|error` | `info` | `--log-level=` on the command line wins |
| `client_timeout <s>` | `60` | idle connections are closed. A client that stops mid-request gets 408. |
| `cgi_timeout <s>` | `10` | a CGI that produces no output for this long is killed: 504 |
| `max_clients <n>` | `1024` | open connections. Above it, new ones wait in the kernel backlog. |

**Server only**

| Directive | Default | |
|---|---|---|
| `listen [ip:]port` | `0.0.0.0:8080` | repeatable. `ip` can be `localhost` or `*`. |
| `server_name name ...` | none | matched against the `Host` header. The first server of a port is the default. |
| `error_page code ... file` | built-in page | e.g. `error_page 500 502 504 errors/50x.html;` |

**Server or location.** Written in a `server`, the directive is the default for all of its
locations. Written in a `location`, it applies to that location only.

| Directive | Default | |
|---|---|---|
| `root dir` | none | `/a/b` is served from `dir/a/b` |
| `alias dir` | none | the location's prefix is replaced: `location /static/ { alias img/; }` serves `/static/x` from `img/x` |
| `index file ...` | `index.html` | tried in order for a directory. May be a CGI (`index index.py;`). |
| `autoindex on\|off` | `off` | list directories that have no index file |
| `allow_methods GET POST DELETE` | all three | others get 405 with `Allow` |
| `client_max_body_size n[K\|M\|G]` | `1M` | larger bodies get 413, before they are sent when the client uses `Expect`. `0` = 1G. |
| `return code [url]` / `return url` | none | 301/302/303/307/308 with a URL, a bare URL (302), or a bare 4xx/5xx |
| `cgi_config .ext interpreter` | none | repeatable, one per extension |
| `upload_store dir` | none | where POSTed files go. Without it (and no CGI), POST is 405. |
| `session on\|off` | `off` | server-side sessions for this location |

Each request first picks a server (port, then `Host`), then the location with the longest
matching prefix (`location /` always exists). It is then handled in this order: `return`,
then `allow_methods`, then CGI (the URI's path holds a configured extension; the rest is
`PATH_INFO`), then upload (POST), then file or directory. A directory without a trailing `/`
is redirected (301), one without an index file is listed (`autoindex on`) or refused (403).

Two servers may share an `ip:port` only if their `server_name`s differ. Anything ambiguous
is refused at startup, with the line number.

## How it works

```text
main ── Poller::epollWait() ── ServerManager::loopReadyEvents()
                                  │
          ┌───────────────────────┼──────────────────────────────┐
   listening socket          client socket                    CGI pipe
   Server::handleServerEvent Server::handleClientEvent        Client::handleCGIOutput
     accept()                  one recv() or one send()         one read() / write()
                               │                                 │
                     HttpRequest (parser, state machine)     CGIResponse (parse the
                       request line → headers → pick           script's headers, Status,
                       server + location → body limit          sessions) → queue response
                       → body (length / chunked)
                               │
                     HttpResponse::route()  ──► redirect · error · file · listing
                               │                 · upload · delete · CGI::start()
                     queue the response, watch EPOLLOUT, send it, back to EPOLLIN
```

After each batch of events, `ServerManager` reaps finished CGIs with
`waitpid(-1, WNOHANG)` and kills those past `cgi_timeout`. It also closes idle clients
(408 if they stopped mid-request) and expires old sessions.

| Directory | |
|---|---|
| `Poller/` | the `epoll` instance and `epoll_wait` |
| `ServerManager/` | the main loop's dispatch, timeouts, CGI supervision |
| `Server/` | one listening socket (`ip:port`): accept, recv, close |
| `Client/` | a connection: buffers, the request in progress, the response being sent |
| `Client/HttpRequest/` | the HTTP parser |
| `Client/HttpResponse/` | routing, static files, listings, uploads, error pages |
| `CGI/` | fork/execve, pipes, environment, parsing the script's output |
| `Session/` | the in-memory session store |
| `ConfigParser/` | tokenizer → parse tree → validated configuration, lookups |
| `Logger/`, `Error/`, `Utils/` | logging, startup errors, shared definitions |
| `config/` | configuration files |
| `Pages/` | the websites: `demo/`, `vhosts/`, `mySites/`, `PasswordManager/` |
| `tools/` | test scripts and testers |
| `archive/` | old files no longer used, kept for reference |

## Resources

- [RFC 9110](https://www.rfc-editor.org/rfc/rfc9110) HTTP semantics, [RFC 9112](https://www.rfc-editor.org/rfc/rfc9112) HTTP/1.1 message syntax (chunked encoding, request parsing)
- [RFC 3875](https://www.rfc-editor.org/rfc/rfc3875) CGI/1.1, [RFC 6265](https://www.rfc-editor.org/rfc/rfc6265) cookies, [RFC 7578](https://www.rfc-editor.org/rfc/rfc7578) multipart/form-data
- `man 7 epoll`, `man 2 epoll_ctl`, `man 7 socket`, `man 2 waitpid`
- [nginx documentation](https://nginx.org/en/docs/): the configuration syntax and behaviour we followed (`location`, `root`/`alias`, `return`, `error_page`)

**Use of AI.** We used Claude (Anthropic) as a reviewer and pair programmer at the end of the
project:
- to review the code against the evaluation sheet
- to find and fix bugs in the event loop, the CGI handling and the request parser
- to implement parts of the configuration rework, the virtual hosts, uploads and sessions
- to write the demo site, the test scripts and this README
