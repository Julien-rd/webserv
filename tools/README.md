# tools/

Scripts for testing webserv. None of them is needed to build or run the server.

| File | What it does | Run (from the repository root, server started) |
|---|---|---|
| `eval_test.sh` | Walks through the evaluation sheet with curl: every configuration, method, upload, redirect, port, CGI and session check, with the command printed for each. | `tools/eval_test.sh [--step] [--quick] [--verbose]` against `./webserv` |
| `EVAL_CHECKLIST.md` | The run-sheet for the defense: answers to the code questions with file and line, what to click in the browser, siege and valgrind commands. | read it |
| `load_test.py` | `siege -b` replacement: N clients request one URL in a loop for T seconds, prints availability and the server's memory. Python 3 standard library only. | `python3 tools/load_test.py http://127.0.0.1:8080/empty.html -c 100 -t 30 --pid $(pgrep -x webserv)` |
| `methods.sh` | Sends every HTTP method to one URL and prints the status next to the expected one (in German). | `tools/methods.sh http://127.0.0.1:8080 /` |
| `stress_test.py` | aiohttp load test of the PasswordManager login page (needs `pip install aiohttp`). | `./webserv config/passwordmanager.conf`, then `python3 tools/stress_test.py` |
| `testers/WebServerTester.py` | The team's black-box test suite (16 tests: methods, chunked bodies, keep-alive, pipelining, slowloris, big bodies). | `./webserv config/passwordmanager.conf`, then `python3 tools/testers/WebServerTester.py --port 7070` |
| `testers/42-intra/` | The tester attached to the evaluation scale, with its configuration. | see `testers/42-intra/README.md` |
