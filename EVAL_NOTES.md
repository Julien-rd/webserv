# Webserv: evaluation notes

State of branch `eval-prep` on 2026-12-06, checked against the evaluation sheet
(`ng_5_webserv.pdf`). For jel-ghna, eprottung and jromann. This file is not committed: these
are team notes, not something the evaluator should read.

**Bottom line:** every item of the evaluation sheet works and is tested, both bonuses
included. All 13 bugs and 13 decisions from the first review are resolved (section 3). What is
left is yours (section 2):
- each of you has to be able to explain the new code, because the defense asks about it
- check that `php-cgi` exists on the evaluation machine
- review the README's "Use of AI" paragraph
- run siege once
- merge the branch

| | Result |
|---|---|
| `tools/eval_test.sh` (the sheet as curl checks) | **128 / 128**, also from a fresh `git clone` |
| Team tester `WebServerTester.py` | **16 / 16** (was 15 / 16) |
| valgrind, ASan + UBSan during the full walkthrough and Ctrl-C mid-CGI | 0 errors, 0 leaks, 3 fds open at exit |
| Load, 100 clients for 30 s (`tools/load_test.py`) | 100 % availability. ~33 000 req/s keep-alive, ~5 700 req/s new connection each. Memory flat. |

## 1. What changed

Seven commits on `eval-prep` (`git log main..eval-prep`). Nothing is pushed.

| Commit | |
|---|---|
| `3e09f92` fix(cgi) | CGI children reaped with `waitpid(-1, WNOHANG)`, never a blocking wait. 504 after the CGI timeout, 502 for failed scripts, no zombies. |
| `3cc764c` fix | **Grade-0 items:** one `recv` or one `send` per client per `epoll_wait`, `send() <= 0` checked, no `errno` after I/O. CGI children close every inherited fd. |
| `067277b` feat | Config rework: line numbers in errors, inheritance, K/M/G sizes, `server_name`, `upload_store`, `session`, `cgi_timeout`, `-t`. Virtual hosts. Routing rewritten (methods for every request, redirects first, CGI by extension anywhere, PHP fixed, `chdir`). Native uploads. Server-side sessions. Parser fixes (B9, GET bodies, 100-continue, 408, 417). |
| `9fb7441` feat | `config/default.conf`, the demo site `Pages/demo`, vhost pages, `config/invalid/*` |
| `2679c11` fix | `Allow` header for PUT/HEAD/..., relative CGI interpreters, `PATH_INFO` fallback |
| `7b75257` chore | `archive/` (unused files), `tools/` (testers, `eval_test.sh`, `EVAL_CHECKLIST.md`, `load_test.py`, 42 tester config) |
| last | docs: README rewritten |

The README is rewritten in the format the current 42 subjects require (italic first line
with your logins; *Description*, *Instructions*, *Resources* with the use of AI). It documents
every directive.

## 2. Left for you

| # | What | Why | Suggestion | Who |
|---|---|---|---|---|
| T1 | **Learn the new code** | The sheet starts with "check the code and ask questions", and every one of you can be asked. Most of `067277b` is new to you. | Split by area, then explain it to each other once. Config: `ConfigParser/` (`EvalTree.cpp` inheritance and listen groups, `DirectiveHandlers.cpp`). Requests: `Client/HttpRequest/` (`resolveTarget`, body limits) and `HttpResponse::route`, `Upload.cpp`. Loop and CGI: `Server`, `ServerManager`, `CGI/`, `Session/`. Everyone: the answers in `tools/EVAL_CHECKLIST.md` section 1. | config: eprottung, requests: jromann, loop/CGI/sessions: jel-ghna |
| T2 | **`php-cgi` on the evaluation machine** | `config/default.conf` uses `/usr/bin/php-cgi`. If it is missing, the PHP links answer 502. Python and `/bin/sh` still make "more than one CGI". | `which php-cgi` on the machine you defend on, and fix the path or drop the `.php` line. | anyone |
| T3 | **"Use of AI" in the README** | Current 42 subjects ask for an honest statement. I wrote a draft of what Claude did in this branch. | Read it, correct it, add your own uses. | team |
| T4 | **Run siege once** | Not installed here: the session's sandbox refused to run a siege extracted from the `.deb`. `tools/load_test.py` measured the same thing (100 %), but the evaluator uses siege. | `siege -b -c 50 -t 30S http://127.0.0.1:8080/empty.html` (commands in `tools/EVAL_CHECKLIST.md` §6) | anyone |
| T5 | **Merge and push** | Everything is on `eval-prep`, unpushed. | Review `git log main..eval-prep`, merge into `main`, push, and do a last `git clone` + `make` + `tools/eval_test.sh`. | jel-ghna |
| T6 | **Keep this file out of the repo** | It talks about grade-0 risks that are fixed now; not useful for an evaluator to read. | Leave it untracked or move it elsewhere. | jel-ghna |

Small decisions I made; change them if you disagree:

| # | Decision | Alternative |
|---|---|---|
| N1 | A directory without index file and with `autoindex off` answers **403**, like nginx and Apache. The 42 intra tester wants 404 there and stops at that check. | Answer 404: one line in `HttpResponse::route` |
| N2 | A request for a CGI script that does not exist answers **404**. The intra tester wants `cgi_tester` to run anyway (`youpla.bla`). | Keep it: running a missing script is wrong |
| N3 | `HEAD`, `PUT`, `OPTIONS`, ... answer **405** with `Allow`. The subject asks for GET, POST, DELETE only. | Implementing `HEAD` would take ~10 lines |
| N4 | Server-side sessions are kept **in memory** (lost on restart, 30 min idle, at most 10 000). The PasswordManager app still has its own file-based login sessions: those are the app's, the bonus is the server's (`/session/`). | Explain both if asked |
| N5 | Paths in configs are **relative to the directory webserv starts in** (the repo root), no hidden `Pages/` prefix. Absolute paths work too. | — |
| N6 | `PATH_INFO` is the part after the script name, or the script's own path when there is none (the subject says "full path as PATH_INFO", and `cgi_tester` needs it). | — |
| N7 | 42 intra tester: everything up to N1 / N2 passes, including the 100 MB chunked POST through `cgi_tester`. | Details: `tools/testers/42-intra/README.md` |

Housekeeping:
- `Pages/PasswordManager/database/` is ignored by git. The app creates its files on first use (tested from an empty folder).
- `Pages/PasswordManager/files/check.sh` needs `large.html` from `archive/files.zip` (see `archive/README.md`).

## 3. The first review, resolved

| # | Was | Now |
|---|---|---|
| B1 | recv **and** send on one event | one I/O call per client per wakeup (`Server::handleClientEvent`) |
| B2 | `send()` 0 unchecked | `n <= 0` closes |
| B3 | `errno` after `recv` | removed, the unused `ERR_RECV` case too |
| B4 | `listen localhost;` uninitialised read | port required, parser rewritten, valgrind clean |
| B5 | parse tree leaked on syntax errors | freed; every `config/invalid/*` is valgrind clean |
| B6 | `allow_methods` ignored for GET/POST/CGI | checked first for every request, 405 + `Allow` |
| B7 | `location /` ignored | merged; an implicit `/` is added only when missing |
| B8 | `return` only for missing paths | applied before anything else |
| B9 | request split after `HTTP/1.1` → 400 | fixed, slowloris test passes |
| B10 | PHP broken | works (`SCRIPT_FILENAME`, `REDIRECT_STATUS`, `chdir`) |
| B11 | CGI looked up under the first root | resolved like static files: 404 / 405 |
| B12 | no `chdir` for CGIs | the child runs in the script's directory |
| B13 | events vector indexed past its size | resized |
| D1 | no virtual hosts | `server_name`, one socket per ip:port, `Host` picks the server |
| D2 | same port twice accepted | refused at startup with the line number |
| D3 | body size in MB only | bytes, K, M, G (you chose this) |
| D4 | only `.pps`, argument required | any file, default `config/default.conf` |
| D5 | regular files without epoll | the answer to give is in `tools/EVAL_CHECKLIST.md` |
| D6 | client sockets leaked into CGIs | the child closes every fd above 2 |
| D7 | uploads only through a CGI | native `upload_store` + the CGI one (you chose both) |
| D8 | no second CGI | Python, PHP, sh |
| D9 | no evaluation config, no listing, `/` 404 | `config/default.conf` + `Pages/demo` cover every item |
| D10 | CGI error bodies dropped | the script's status and body are passed through |
| D11 | CGI timeout hard-coded | `cgi_timeout` directive, default 10 s |
| D12 | repo clutter | `archive/`, `tools/`, new README |
| D13 | `max-age=3600` | `Cache-Control: no-cache` |
| minor | `EMFILE` spin, double close, CGI env, GET bodies, autoindex escaping, `SIGPIPE` in children, chunk framing counted in the limit | all fixed |

## 4. The evaluation sheet, item by item

How to show each item: `tools/eval_test.sh --step` (pauses after each section) and
`tools/EVAL_CHECKLIST.md`.

| Sheet item | Status | Show it with |
|---|---|---|
| epoll, one loop, read+write watched together | Works | `main.cpp:103`, `ServerManager.cpp:166`, `Client.cpp:219` |
| One read or one write per client per wait | Works | `Server.cpp:238` |
| -1 **and** 0 checked, client removed | Works | `Server.cpp:223`, `Client.cpp:226`, `CGI.cpp:285/317` |
| No errno after I/O | Works | `grep -rn errno --include=*.cpp .` |
| Every fd through epoll | Works | sockets and pipes; regular files: rehearse the `EPERM` answer |
| No relink | Works | `make` twice; only touched files recompile |
| Servers on different ports | Works | `localhost:8080` vs `localhost:8081` |
| Servers with different host names | Works | `curl --resolve example.com:8080:127.0.0.1 http://example.com:8080/`, or `example.localhost:8080` in a browser |
| Default error page | Works | `/nope`; edit `error_page 404` and restart |
| Client body limit | Works | the sheet's curl against `/limit/` (64 bytes): 201 / 413 |
| Routes to directories, default file | Works | `root`, `alias /static/`, `index`, `/session/` → `index.py` |
| Methods per route | Works | `DELETE /private/secret.txt` 405, `DELETE /uploads/x` 204 |
| GET, POST, DELETE, unknown | Works | 200 / 201 / 204 / 501, no crash |
| Upload and get back | Works | `/upload.html`, or `curl -F file=@x localhost:8080/uploads/` |
| Browser: static site, wrong URL, listing, redirect | Works | `/`, `/nope`, `/files/`, `/old/`, `/42` |
| Several ports, several sites | Works | 8080 and 8081 in the browser |
| Same port twice | Works | `./webserv config/invalid/same_port.conf` refused |
| Two instances, common ports | Works | the second exits: `cannot listen on 0.0.0.0:8080` |
| Siege > 99.5 %, no leak, no hanging connection | Works | measured with `load_test.py`; run siege on the day (T4) |
| Bonus: cookies and sessions | Works | `/session/`: counter, name kept on the server, logout |
| Bonus: more than one CGI | Works | Python, PHP (T2), sh |

## 5. How data flows

The diagram is on the page version of these notes. In text, see the README's *How it works*.

1. **Startup.** `main` reads the arguments and parses the config file: tokens → `Node` tree →
   `t_config`. Server-level directives are copied into each location. `validateConfig` groups
   servers by `ip:port` (one listening socket each) and refuses ambiguous ports.
   `ServerManager::startServers` opens the sockets and adds them to epoll.
2. **One loop.** `epoll_wait` → `loopReadyEvents`. `data.u64` tells sockets from CGI pipes:
   pipes are tagged `cgiId << 32 | clientFd << 16 | pipeFd`.
3. **Accept.** On a listening socket: `accept()` until it would block. A new `Client` knows its
   listen group (all servers on that port) and is watched for `EPOLLIN`.
4. **Read.** One `recv()` (64 KB) per wakeup. `HttpRequest` parses incrementally and the
   consumed bytes leave the buffer. When the headers are complete, `resolveTarget` picks the
   server by `Host` and the location by longest prefix. That fixes the body limit: 413 before
   the body is sent, or 100 Continue. Then the body is read (length or chunked).
5. **Route.** `HttpResponse::route`, in order:
   `return` → `allow_methods` (405) → CGI script → upload (POST) → stat (404) → DELETE →
   directory (301 / index / listing / 403) → file.
6. **CGI.** `CGI::start`: two pipes, `fork`. The child closes inherited fds, `chdir`s to the
   script's directory and `execve`s `interpreter script`. The body goes to its stdin on
   `EPOLLOUT`, stdout is read on `EPOLLIN`. After EOF **and** the exit (reaped by
   `superviseCGIs`), `CGIResponse::buildFromOutput` turns the script's headers into the
   response: `Status`, `Location`, `X-Session-*`.
7. **Sessions.** For a `session on` location, `Client::prepareSession` finds or creates the
   session from the `webserv_session` cookie, counts the request, passes `SESSION_*` to the
   CGI and adds `Set-Cookie` when the session is new.
8. **Send.** The response is queued, the client switches to `EPOLLIN | EPOLLOUT`, one `send()`
   per wakeup, then back to `EPOLLIN` (keep-alive) or close. After an error the server drains
   input for up to 2 s before closing, so the client reads the error instead of a reset.
9. **Every pass.** `timeoutClients` (once a second): idle → close, half a request → 408.
   `superviseCGIs`: reap, timeout → 504, expire sessions.
