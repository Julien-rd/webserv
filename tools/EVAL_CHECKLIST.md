# Evaluation day checklist

The run-sheet for the defense, in the order of the evaluation sheet. What curl can check is
automated in `tools/eval_test.sh` (one section per sheet item, each command printed so it can
be re-typed). This file covers the rest: the code questions, the browser, siege, valgrind.

## Before the evaluator arrives

```sh
git clone <repo> webserv-eval && cd webserv-eval      # empty folder, as the sheet asks
make                                                  # -Wall -Wextra -Werror -std=c++98
make                                                  # "Nothing to be done for 'all'": no relink
which php-cgi python3                                 # the CGIs in config/default.conf
./webserv -t                                          # prints the parsed configuration
./webserv                                             # config/default.conf
tools/eval_test.sh --quick                            # second terminal: everything green?
```

If `php-cgi` is somewhere else, fix the `cgi_config .php` line in `config/default.conf`.

## 1. Check the code and ask questions

| Question | Answer | Show |
|---|---|---|
| Basics of an HTTP server | It listens on TCP sockets. A client sends a request line, headers and maybe a body (`Content-Length` or `chunked`). The server picks a server block by port and `Host`, then a location by longest prefix, and answers with a status line, headers and a body. HTTP/1.1 connections stay open (keep-alive) unless one side says `Connection: close`. | `Pages/demo/about.html` explains the same |
| Which function for I/O multiplexing? | `epoll`: `epoll_create`, `epoll_ctl`, `epoll_wait`. Level-triggered, one instance. | `Poller/Poller.cpp:20`, `:30` |
| How does it work? | The kernel keeps a list of fds and the events we want (read, write). `epoll_wait` sleeps until some are ready or the timeout runs out (1 s, 5 ms while a finished CGI waits to be reaped) and returns only the ready ones. | |
| Only one `epoll_wait`? Accept, read and write? | One loop, one `epoll_wait`: `main.cpp:103`. Each ready fd is dispatched by type in `ServerManager::loopReadyEvents` (`ServerManager/ServerManager.cpp:166`): listening socket → `accept` (`Server/Server.cpp:184`), client → `Server::handleClientEvent`, CGI pipe → `CGI`. | |
| Read and write checked **at the same time** | A client is watched for `EPOLLIN`; while a response is queued for `EPOLLIN \| EPOLLOUT` (`Client/Client.cpp:219`), and back to `EPOLLIN` once it is sent. Both come from the same `epoll_wait`. | |
| One read **or** one write per client per `epoll_wait` | `Server::handleClientEvent` (`Server/Server.cpp:238`): if a response is queued and `EPOLLOUT` is set, one `send()` and return; otherwise one `recv()`. Never both. | |
| Errors from read/recv/write/send remove the client | `recv` (`Server/Server.cpp:223`): `<= 0` closes the connection. `send` (`Client/Client.cpp:226`): `<= 0` closes. CGI pipes: `write` (`CGI/CGI.cpp:285`), `read` (`CGI/CGI.cpp:317`): `-1` ends the CGI with 502, `0` is end of output. | |
| Return value checked for -1 **and** 0 | Yes, all four places above. | |
| `errno` after read/recv/write/send? | Never. Besides comments, `grep -rn errno --include=*.cpp .` only finds `epoll_create`/`epoll_wait` (EINTR on Ctrl-C), the setup of the listening sockets and `close()` (`Error/Error.cpp`), and `strtoul` in the header parser. | run the grep |
| Every fd through epoll? | Sockets and CGI pipes: yes, all of them. Regular files (static files, error pages, uploads) are read and written directly: epoll cannot watch regular files (`epoll_ctl` refuses them with `EPERM`), a disk file is always "ready". | `Client/HttpResponse/HttpResponse.cpp:289` |
| CGI | `fork` (`CGI/CGI.cpp:189`), the child `chdir`s to the script's directory (`:202`) and `execve`s the interpreter with the script as argument (`:275`). Body on stdin through a pipe (un-chunked first), output read from a pipe until EOF, both pipes in epoll. Children are reaped with `waitpid(-1, WNOHANG)` (`ServerManager/ServerManager.cpp:136`), never a blocking wait. A script that stays silent for `cgi_timeout` seconds is killed: 504. The output is kept whole until EOF (for `Content-Length`), at most 128M (`MAX_CGI_OUTPUT`, `Utils/Macros.hpp`; more than the 100 MB the 42 tester sends through its CGI): a script that never stops writing is killed, 502. | |
| Timeouts | `ServerManager::timeoutClients` (`ServerManager/ServerManager.cpp:98`): idle connections are closed after `client_timeout`, a client that stops in the middle of a request gets 408. | |
| No relink | `make` twice. Object files and dependency files live in `objects/`. | |

## 2. Configuration

`tools/eval_test.sh` section 1. By hand, in front of the evaluator:

- **Change the 404 page:** edit `error_page 404 ...` in `config/default.conf` (or the file it
  points to, `Pages/demo/errors/404.html`), restart, open
  [localhost:8080/nope](http://localhost:8080/nope). Responses carry `Cache-Control: no-cache`,
  so the browser shows the new page.
- **Body limit:** the sheet's command against `/limit/` (64 bytes):
  ```sh
  curl -X POST -H "Content-Type: plain/text" --data "BODY IS HERE write something shorter or longer than body limit" http://localhost:8080/limit/
  ```
  Short body → 201, long → 413. Change `client_max_body_size 64;` to see the other side.
- **Host names:** `curl --resolve example.com:8080:127.0.0.1 http://example.com:8080/`
- **Their own config:** `./webserv -t their.conf` shows how it was read, or the line of the error.

## 3. Basic checks

`tools/eval_test.sh` section 2. By hand with telnet:

```text
$ telnet localhost 8080
GET / HTTP/1.1
Host: localhost
                        <- empty line: the answer comes, the connection stays open
BREW / HTTP/1.1         <- unknown method, then an empty line: 501, the server keeps running
```

Upload and get it back: [localhost:8080/upload.html](http://localhost:8080/upload.html), pick a
file, then open it from the list or from [/uploads/](http://localhost:8080/uploads/) and delete it
with the DELETE button.

## 4. Check with a browser

Open the developer tools, *Network* tab, then:

| Open | Look at |
|---|---|
| [localhost:8080](http://localhost:8080/) | a full static site: HTML, CSS, SVG, JavaScript; request and response headers |
| [/this/does/not/exist](http://localhost:8080/this/does/not/exist) | 404 with the custom page |
| [/files/](http://localhost:8080/files/) | directory listing (`autoindex on`), file names with spaces |
| [/old/](http://localhost:8080/old/) and [/42](http://localhost:8080/42) | 301 and 302 redirects, `Location` header |
| [/private/](http://localhost:8080/private/) | 403: directory without index, listing off |
| [/errors.html](http://localhost:8080/errors.html) | one link per status code (404, 403, 301, 302, 502, 504) |
| [/cgi.html](http://localhost:8080/cgi.html) | Python, PHP, sh, forms, a slow CGI |
| [/session/](http://localhost:8080/session/) | *Application → Cookies*: `webserv_session` |

## 5. Port issues

- **Several ports, several sites:** [localhost:8080](http://localhost:8080/) and
  [localhost:8081](http://localhost:8081/) are different sites. Same port, other host name:
  [example.localhost:8080](http://example.localhost:8080/) and
  [test.localhost:8080](http://test.localhost:8080/) (browsers send `*.localhost` to 127.0.0.1).
- **Same port twice in one config:** `./webserv config/invalid/same_port.conf` → refused, with
  the line number. Two servers may share a port only when their `server_name`s differ (virtual
  hosts), which is what the 8080 servers do.
- **Two instances with common ports:** start `./webserv` a second time → `cannot listen on
  0.0.0.0:8080`, exit code 1. If one of its ports cannot be opened, the second instance does not
  start at all: half a configuration would serve the wrong sites without anyone noticing.

## 6. Siege and stress test

```sh
# macOS: brew install siege        Ubuntu: sudo apt install siege
siege -b -c 50 -t 30S http://127.0.0.1:8080/empty.html     # availability must be > 99.5 %
siege -b -c 50 http://127.0.0.1:8080/empty.html            # "indefinitely": stop with Ctrl-C
```

In another terminal while siege runs:

```sh
watch -n 1 'ps -o rss,vsz,etime -p $(pgrep -x webserv)'    # memory: must not keep growing
ls /proc/$(pgrep -x webserv)/fd | wc -l                    # after siege stops: back to 6
ss -tan state established '( sport = :8080 )' | wc -l      # no hanging connections
```

Without siege: `python3 tools/load_test.py http://127.0.0.1:8080/empty.html -c 100 -t 30 --pid
$(pgrep -x webserv)` does the same and prints availability and memory. Measured here: 100 %
availability, ~30 000 requests/s with keep-alive, ~5 800/s with a new connection per request,
memory unchanged.

If siege reports failures only after tens of thousands of short connections, look at `ss -s`:
the client machine may be out of local ports (TIME-WAIT), which is not a server problem.

## 7. Memory leaks

```sh
make runval                      # valgrind --leak-check=full --track-fds=yes ./webserv
tools/eval_test.sh --quick       # second terminal
                                 # Ctrl-C in the first one
```

Expect `All heap blocks were freed -- no leaks are possible` and `FILE DESCRIPTORS: 3 open
(3 std)`. Also with a broken config: `valgrind --leak-check=full ./webserv
config/invalid/syntax.conf`. Pressing Ctrl-C while a CGI runs (`/cgi-bin/slow.py`) also
exits cleanly: the child is killed and reaped.

## Bonus

- **Cookies and sessions:** [/session/](http://localhost:8080/session/). Reload and the request
  counter goes up. Enter a name: it is stored *on the server*, the browser only holds the
  random `webserv_session` id (*Application → Cookies*). A private window is a new session.
  "End session" deletes it on the server and expires the cookie. `config/passwordmanager.conf`
  runs a second, bigger example (login with sessions stored by the CGI scripts).
- **More than one CGI:** Python (`env.py`), PHP through `php-cgi` (`hello.php`), and `/bin/sh`
  (`hello.sh`), all from [/cgi.html](http://localhost:8080/cgi.html).

## Things evaluators like to try

| Try | Expected |
|---|---|
| `curl -X DELETE localhost:8080/private/secret.txt` | 405 with `Allow: GET` |
| a 30 MB upload to `/uploads/` (limit 20M) | 413 at once, before the body is sent |
| `/cgi-bin/loop.py` (endless loop) | 504 after 10 s, the rest of the site keeps working |
| `/cgi-bin/crash.py` | 502 |
| `/cgi-bin/spam.py` (writes forever) while watching `VmRSS` | 502 in under a second, memory goes back down |
| telnet, type half a request, wait 60 s | 408, connection closed |
| `curl -H "Transfer-Encoding: chunked" --data-binary @Makefile localhost:8080/cgi-bin/echo.py` | the Makefile back |
| `printf 'GET / HTTP/1.1\r\n\r\n' \| nc localhost 8080` | 400 (HTTP/1.1 requires `Host`) |
| killing the server with Ctrl-C | clean exit, no leaks, no zombie CGI |
