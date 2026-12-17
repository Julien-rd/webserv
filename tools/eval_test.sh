#!/usr/bin/env bash
# Walks through the evaluation sheet with curl, against config/default.conf.
#
#   ./webserv                     # terminal 1, from the repository root
#   tools/eval_test.sh            # terminal 2: every section
#   tools/eval_test.sh --step     # wait for Enter after each section (for the defense)
#   tools/eval_test.sh --quick    # skip the slow parts (CGI timeout, load test)
#   tools/eval_test.sh --verbose  # also print each response's status line and headers
#
# Each check prints the command, so it can be copied and run by hand.
# The parts that need a person (browser, siege, valgrind) are in tools/EVAL_CHECKLIST.md.

cd "$(dirname "$0")/.." || exit 1

HOST=${HOST:-127.0.0.1}
PORT=${PORT:-8080}
PORT2=${PORT2:-8081}
B="http://$HOST:$PORT"
STEP=0 QUICK=0 VERBOSE=0
for arg in "$@"; do
    case $arg in
        --step) STEP=1 ;;
        --quick) QUICK=1 ;;
        --verbose) VERBOSE=1 ;;
        *) sed -n '2,11p' "$0" | sed 's/^# \{0,1\}//'; exit 2 ;;
    esac
done

TMP=$(mktemp -d)
trap 'rm -rf "$TMP"' EXIT
BODY=$TMP/body HEAD=$TMP/head JAR=$TMP/cookies
PASS=0 FAIL=0 FAILED=()

if [ -t 1 ]; then G=$'\e[32m' R=$'\e[31m' Y=$'\e[33m' D=$'\e[2m' BOLD=$'\e[1m' N=$'\e[0m'; else G= R= Y= D= BOLD= N=; fi

section() {
    if [ "$STEP" = 1 ] && [ -n "$SECTION" ]; then read -r -p "${D}Enter for the next section...${N}" _; fi
    SECTION=$1
    printf '\n%s== %s ==%s\n' "$BOLD" "$1" "$N"
}
note() { printf '   %s%s%s\n' "$Y" "$*" "$N"; }
ok()   { PASS=$((PASS + 1)); printf '   %sPASS%s  %s\n' "$G" "$N" "$1"; }
ko()   { FAIL=$((FAIL + 1)); FAILED+=("$SECTION: $1"); printf '   %sFAIL%s  %s\n' "$R" "$N" "$1"; }
show() { printf '         %s$ %s%s\n' "$D" "$*" "$N"; }

# expect CODE[|CODE] "what" curl-arguments...   (the response stays in $BODY / $HEAD)
expect() {
    local want=$1 what=$2; shift 2
    show "curl $*"
    local got
    got=$(curl -s -m 30 -o "$BODY" -D "$HEAD" -w '%{http_code}' "$@" 2>/dev/null)
    if [ "$VERBOSE" = 1 ]; then sed 's/^/           /' "$HEAD" | tr -d '\r'; fi
    if [[ "|$want|" == *"|$got|"* ]]; then ok "$got  $what"; else ko "$what (got $got, want $want)"; fi
}
# body_has "text" "what": the last response's body contains the text
body_has() { if grep -qF -- "$1" "$BODY"; then ok "body: $2"; else ko "body: $2 (no \"$1\")"; fi; }
# head_has "regex" "what": a header of the last response matches (case-insensitive)
head_has() { if tr -d '\r' < "$HEAD" | grep -qiE -- "$1"; then ok "header: $2"; else ko "header: $2 (no /$1/)"; fi; }
# raw "bytes": sends a raw request (like telnet) and keeps the answer in $BODY
raw() {
    show "printf '${1//%/%%}' | nc $HOST $PORT"
    exec 3<>"/dev/tcp/$HOST/$PORT" || { ko "connect"; return; }
    printf '%b' "$1" >&3
    timeout 5 cat <&3 > "$BODY"
    exec 3<&- 3>&-
}
status_is() {
    local got
    got=$(head -1 "$BODY" | tr -d '\r')
    if [[ "$got" == "HTTP/1.1 $1"* ]]; then ok "$got  $2"; else ko "$2 (got \"$got\")"; fi
}
server_alive() {
    if curl -s -m 5 -o /dev/null "$B/"; then ok "server still answers"; else ko "server is down"; fi
}

# --------------------------------------------------------------------------------------
section "0. Setup"
if ! curl -s -m 3 -o /dev/null "$B/"; then
    echo "   webserv does not answer on $B. Start it first, from the repository root:"
    echo "       make && ./webserv"
    exit 1
fi
PID=$(pgrep -x webserv | head -1)
note "webserv answers on $B${PID:+ (pid $PID)}"

# --------------------------------------------------------------------------------------
section "1. Configuration: several servers on different ports"
expect 200 "port $PORT: the demo site" "$B/"
body_has "webserv demo" "demo start page"
expect 200 "port $PORT2: another website" "http://$HOST:$PORT2/"
body_has "yooo whats up" "mySites start page"

section "1. Configuration: several servers with different host names"
expect 200 "example.com on port $PORT" --resolve "example.com:$PORT:$HOST" "http://example.com:$PORT/"
body_has "Welcome to example.com" "example.com page"
expect 200 "www.example.com (second server_name)" --resolve "www.example.com:$PORT:$HOST" "http://www.example.com:$PORT/"
body_has "Welcome to example.com" "example.com page"
expect 200 "test.local through a Host header" -H "Host: test.local" "$B/"
body_has "Welcome to test.local" "test.local page"
expect 200 "unknown host name: the first server is the default" -H "Host: nobody.example" "$B/"
body_has "webserv demo" "demo start page"

section "1. Configuration: default error page"
expect 404 "missing file: custom 404 page" "$B/this/does/not/exist"
body_has "There is no file at this address" "Pages/demo/errors/404.html"
expect 404 "the other port uses it too" "http://$HOST:$PORT2/nope"
body_has "There is no file at this address" "Pages/demo/errors/404.html"
note "To try another page: edit 'error_page 404 ...' in config/default.conf and restart."

section "1. Configuration: client body limit (64 bytes in /limit/)"
expect 201 "shorter than the limit" -X POST -H "Content-Type: plain/text" --data "BODY IS HERE write something shorter" "$B/limit/"
expect 413 "longer than the limit" -X POST -H "Content-Type: plain/text" --data "BODY IS HERE write something longer than the body limit of sixty four bytes" "$B/limit/"
body_has "larger than client_max_body_size" "custom 413 page"
expect 413 "chunked body longer than the limit" -X POST -H "Transfer-Encoding: chunked" --data "BODY IS HERE write something longer than the body limit of sixty four bytes" "$B/limit/"
rm -f Pages/demo/uploads/upload-*.txt Pages/demo/uploads/upload-*.bin

section "1. Configuration: routes to different directories"
expect 200 "/files/hello.txt from root Pages/demo" "$B/files/hello.txt"
expect 200 "/static/logo.svg from alias Pages/demo/images/" "$B/static/logo.svg"
head_has "^Content-Type: image/svg\+xml" "SVG content type"
expect 200 "example.com serves its own directory" -H "Host: example.com" "$B/index.html"
body_has "Welcome to example.com" "Pages/vhosts/example.com/index.html"

section "1. Configuration: default file for a directory"
expect 200 "/ serves index.html" "$B/"
expect 200 "/vegetables/ on $PORT2 serves veggies.html (index veggies.html)" "http://$HOST:$PORT2/vegetables/"
expect 200 "/session/ serves index.py (index can be a CGI)" "$B/session/"
expect 301 "a directory without its '/' is redirected" "$B/files"
head_has "^Location: (http://[^/]+)?/files/$" "Location /files/"
expect 403 "no index file and autoindex off: 403" "$B/private/"
expect 200 "autoindex on: listing" "$B/files/"
body_has "hello.txt" "listing shows hello.txt"

section "1. Configuration: accepted methods per route"
expect 405 "DELETE in /private/ (allow_methods GET)" -X DELETE "$B/private/secret.txt"
head_has "^Allow: GET$" "Allow lists the accepted methods"
expect 200 "the file is still there" "$B/private/secret.txt"
printf 'delete me\n' > "$TMP/victim.txt"
expect 201 "upload a file to delete" --data-binary @"$TMP/victim.txt" "$B/uploads/eval-victim.txt"
expect 204 "DELETE in /uploads/ (allow_methods GET POST DELETE)" -X DELETE "$B/uploads/eval-victim.txt"
expect 404 "it is gone" "$B/uploads/eval-victim.txt"
expect 405 "POST to a static page" -X POST --data "x=1" "$B/about.html"

# --------------------------------------------------------------------------------------
section "2. Basic checks: GET, POST, DELETE, unknown methods"
expect 200 "GET a page" "$B/about.html"
expect 200 "POST a form to a CGI" --data "name=evaluator&message=hello" "$B/cgi-bin/env.py"
body_has "name=evaluator&amp;message=hello" "the CGI read the body"
expect 201 "POST a raw body to /uploads/" --data-binary "plain text body" "$B/uploads/eval-post.txt"
expect 204 "DELETE it" -X DELETE "$B/uploads/eval-post.txt"
expect 404 "DELETE something missing" -X DELETE "$B/uploads/eval-post.txt"
expect 501 "unknown method BREW" -X BREW "$B/"
expect 501 "lower-case 'get' is another method" -X get "$B/"
expect 405 "known method that is not supported: PUT" -X PUT --data "x" "$B/"
expect 405 "HEAD" -I "$B/"
raw 'HELLO\r\n\r\n'
status_is 400 "garbage request line"
raw 'GET / HTTP/2.0\r\nHost: x\r\n\r\n'
status_is 505 "unsupported HTTP version"
raw 'GET / HTTP/1.1\r\n\r\n'
status_is 400 "HTTP/1.1 without Host"
raw 'GET / HTTP/1.0\r\n\r\n'
status_is 200 "HTTP/1.0 without Host is fine"
raw 'GET /%zz HTTP/1.1\r\nHost: x\r\n\r\n'
status_is 400 "bad percent-encoding"
raw 'GET /../../../etc/passwd HTTP/1.1\r\nHost: x\r\n\r\n'
status_is 400 "path leaving the root"
server_alive

section "2. Basic checks: upload a file and get it back"
expect 201 "multipart/form-data upload (like a browser form)" -F "file=@README.md" "$B/uploads/"
LOCATION=$(tr -d '\r' < "$HEAD" | sed -n 's/^Location: //Ip' | head -1)
if [ -n "$LOCATION" ]; then
    ok "Location: $LOCATION"
    expect 200 "get it back" "$B$LOCATION"
    if cmp -s "$BODY" README.md; then ok "same bytes as README.md"; else ko "content differs from README.md"; fi
    expect 204 "delete it" -X DELETE "$B$LOCATION"
else
    ko "201 without a Location header"
fi
head -c 3000000 /dev/urandom > "$TMP/random.bin"
expect 201 "3 MB binary file, raw body" --data-binary @"$TMP/random.bin" "$B/uploads/eval-random.bin"
expect 200 "get it back" "$B/uploads/eval-random.bin"
if cmp -s "$BODY" "$TMP/random.bin"; then ok "identical bytes"; else ko "the file changed"; fi
expect 201 "the same, chunked" -H "Transfer-Encoding: chunked" --data-binary @"$TMP/random.bin" "$B/uploads/eval-chunked.bin"
expect 200 "get it back" "$B/uploads/eval-chunked.bin"
if cmp -s "$BODY" "$TMP/random.bin"; then ok "identical bytes"; else ko "the file changed"; fi
curl -s -o /dev/null -X DELETE "$B/uploads/eval-random.bin"
curl -s -o /dev/null -X DELETE "$B/uploads/eval-chunked.bin"
expect 413 "larger than /uploads/'s 20M: refused before the body is sent" -H "Expect: 100-continue" -H "Content-Length: 30000000" --data "x" "$B/uploads/too-big.bin"

# --------------------------------------------------------------------------------------
section "3. What the browser shows (check the Network tab too)"
expect 200 "static site: HTML" "$B/about.html"
head_has "^Content-Type: text/html" "text/html"
expect 200 "static site: CSS" "$B/style.css"
head_has "^Content-Type: text/css" "text/css"
expect 200 "static site: JavaScript" "$B/upload.js"
head_has "^Content-Type: (text|application)/javascript" "javascript"
expect 200 "empty page" "$B/empty.html"
head_has "^Content-Length: 0$" "Content-Length: 0"
expect 301 "redirect: return 301 /about.html" "$B/old/"
head_has "^Location: .*/about.html$" "Location /about.html"
expect 302 "redirect: return 302 https://42.fr/" "$B/42"
head_has "^Location: https://42.fr/$" "Location https://42.fr/"
note "Open $B/ in the browser; tools/EVAL_CHECKLIST.md lists what to click."

# --------------------------------------------------------------------------------------
section "4. Port issues"
show "./webserv config/invalid/same_port.conf"
if timeout 3 ./webserv config/invalid/same_port.conf > "$BODY" 2>&1; then
    ko "a configuration with the same port twice was accepted"
else
    [ $? = 124 ] && ko "webserv started with the same port twice" || ok "refused: $(grep -o 'port .*' "$BODY" | head -1)"
fi
show "./webserv config/invalid/same_port_one_server.conf"
if timeout 3 ./webserv config/invalid/same_port_one_server.conf > "$BODY" 2>&1; then ko "accepted"; else
    [ $? = 124 ] && ko "webserv started" || ok "refused: $(grep -o 'listen .*' "$BODY" | head -1)"
fi
show "./webserv     (a second instance while the first one runs)"
if timeout 3 ./webserv > "$BODY" 2>&1; then ko "second instance exited 0"; else
    [ $? = 124 ] && ko "a second instance started on the same ports" || ok "second instance refused: $(grep -o 'cannot listen.*' "$BODY" | head -1)"
fi
server_alive
for f in config/invalid/*.conf; do
    if timeout 3 ./webserv -t "$f" > "$BODY" 2>&1; then ko "$f accepted"; else ok "$(sed -n 's/.*\] //p' "$BODY" | head -1)"; fi
done

# --------------------------------------------------------------------------------------
section "5. Stress test (siege -b replacement: tools/load_test.py)"
if [ "$QUICK" = 1 ]; then
    note "skipped (--quick)"
elif ! command -v python3 > /dev/null; then
    note "python3 not found: use siege, see tools/EVAL_CHECKLIST.md"
else
    FDS_BEFORE=${PID:+$(ls /proc/$PID/fd 2>/dev/null | wc -l)}
    show "python3 tools/load_test.py $B/empty.html -c 100 -t 10 ${PID:+--pid $PID}"
    python3 tools/load_test.py "$B/empty.html" -c 100 -t 10 ${PID:+--pid $PID} | tee "$BODY" | sed 's/^/         /'
    AVAIL=$(sed -n 's/^availability: *\([0-9.]*\).*/\1/p' "$BODY")
    if awk "BEGIN{exit !($AVAIL > 99.5)}"; then ok "availability $AVAIL % > 99.5 %"; else ko "availability $AVAIL %"; fi
    if [ -n "$PID" ]; then
        sleep 1
        FDS_AFTER=$(ls /proc/$PID/fd 2>/dev/null | wc -l)
        if [ "$FDS_AFTER" -le "$FDS_BEFORE" ]; then ok "no hanging connections ($FDS_AFTER open fds, $FDS_BEFORE before)"; else ko "$FDS_AFTER open fds after the test, $FDS_BEFORE before"; fi
    fi
    server_alive
fi

# --------------------------------------------------------------------------------------
section "Bonus: more than one CGI"
expect 200 "Python" "$B/cgi-bin/env.py?a=1&b=2"
body_has "QUERY_STRING" "CGI variables"
expect 200 "Python with PATH_INFO" "$B/cgi-bin/env.py/some/path"
body_has "/some/path" "PATH_INFO"
expect 200 "PHP (php-cgi)" "$B/cgi-bin/hello.php?name=evaluator"
body_has "Hello, evaluator!" "PHP read \$_GET"
expect 200 "PHP with POST" --data "name=poster" "$B/cgi-bin/hello.php"
body_has "Hello, poster!" "PHP read \$_POST"
expect 200 "shell script" "$B/cgi-bin/hello.sh?x=1"
body_has "Hello from /bin/sh" "sh output"
expect 200 "runs in its own directory (relative path)" "$B/cgi-bin/relative.py"
body_has "relative path" "read data.txt"
expect 200 "chunked request body: un-chunked for the CGI" -H "Transfer-Encoding: chunked" --data-binary @Makefile "$B/cgi-bin/echo.py"
if cmp -s "$BODY" Makefile; then ok "echo.py got exactly the Makefile"; else ko "echo.py got something else"; fi
expect 502 "a script that fails" "$B/cgi-bin/crash.py"
expect 502 "a script that never stops writing is killed at 128M of output" "$B/cgi-bin/spam.py"
server_alive
expect 404 "a script that does not exist" "$B/cgi-bin/missing.py"
expect 405 "DELETE on a CGI location" -X DELETE "$B/cgi-bin/env.py"
if [ "$QUICK" = 0 ]; then
    show "curl $B/cgi-bin/slow.py &  curl $B/about.html"
    curl -s -o /dev/null "$B/cgi-bin/slow.py" &
    sleep 0.3
    T=$(curl -s -o /dev/null -w '%{time_total}' "$B/about.html")
    if awk "BEGIN{exit !($T < 1)}"; then ok "a 3 s CGI does not block other clients (${T}s)"; else ko "other clients waited ${T}s"; fi
    wait
    expect 504 "an endless script is killed after cgi_timeout (10 s)" "$B/cgi-bin/loop.py"
fi

# --------------------------------------------------------------------------------------
section "Bonus: cookies and sessions"
rm -f "$JAR"
expect 200 "first visit" -c "$JAR" -b "$JAR" "$B/session/"
head_has "^Set-Cookie: webserv_session=[0-9a-f]{32}; Path=/; Max-Age=1800; HttpOnly" "session cookie"
body_has "<strong>1</strong>" "request 1 of the session"
expect 200 "second visit with the cookie" -c "$JAR" -b "$JAR" "$B/session/"
body_has "<strong>2</strong>" "the server remembers: request 2"
expect 303 "store a name in the session" -c "$JAR" -b "$JAR" --data "name=Evaluator&color=%23aa0000" "$B/session/index.py"
expect 200 "next visit" -c "$JAR" -b "$JAR" "$B/session/"
body_has "Welcome back, Evaluator!" "the name was kept on the server"
expect 200 "without the cookie: a new session" "$B/session/"
body_has "Hello! Tell me your name." "new visitor"
expect 303 "end the session" -c "$JAR" -b "$JAR" --data "logout=1" "$B/session/index.py"
head_has "^Set-Cookie: webserv_session=; .*Max-Age=0" "cookie deleted"
expect 200 "after logout" -c "$JAR" -b "$JAR" "$B/session/"
body_has "<strong>1</strong>" "a fresh session"

# --------------------------------------------------------------------------------------
section "Result"
server_alive
printf '\n   %s%d passed%s, %s%d failed%s\n' "$G" "$PASS" "$N" "$([ "$FAIL" = 0 ] && echo "$G" || echo "$R")" "$FAIL" "$N"
for f in "${FAILED[@]}"; do printf '   %s- %s%s\n' "$R" "$f" "$N"; done
[ "$FAIL" = 0 ]
