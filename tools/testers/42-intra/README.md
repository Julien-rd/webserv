# 42 intra tester

`tester` and `cgi_tester` are the Linux binaries attached to the evaluation scale,
`YoupiBanane/` is the directory tree `tester` expects. They are optional: the evaluation
sheet does not use them.

```sh
./webserv tools/testers/42-intra/tester.conf          # terminal 1, repository root
tools/testers/42-intra/tester http://localhost:8000   # terminal 2, press Enter a few times
```

Every check passes, including the 100 MB chunked POST through `cgi_tester`, up to two
where the tester expects something webserv deliberately does differently. The tester stops
at the first failure, so the checks after them (`/post_body`, many parallel workers) are not
run:

| Request | Tester wants | webserv answers | Why |
|---|---|---|---|
| `GET /directory/Yeah/` (directory, no index file, no listing) | 404 | 403 Forbidden | same as nginx and Apache: the directory exists, listing it is refused |
| `POST /directory/youpla.bla` (no such file) | 200 from `cgi_tester` | 404 Not Found | a CGI script that does not exist is not run |

`uploads/` receives what the tester POSTs to `/post_body`.
