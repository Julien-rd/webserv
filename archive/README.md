# archive/

Files that are no longer used by the server, its configurations or its tests. They are
kept here, out of the way, instead of being deleted. Nothing in the build reads them.

| Path | What it was |
|---|---|
| `files.zip` | test files for `Pages/PasswordManager/files/check.sh`; only `large.html` (5 MB) is not in that folder: `unzip -o archive/files.zip large.html -d Pages/PasswordManager/files/` before running it |
| `ignore/` | early CGI experiments (`env.py`, `noheader.py`, `cgi_env_test.sh`) |
| `cgi-bin/`, `CGI-cgi-bin/` | two near-identical first CGI test folders (`cgi-inspect.py` uses the `cgi` module, removed in Python 3.13) |
| `config.pps` | the old root configuration (body sizes in MB, roots under `Pages/`) |
| `test.py` | a one-off broken-header request |
| `TODO`, `ServerManager-notes.txt` | old notes; their points are done (paths, CGI timeouts, pipe cleanup) |
| `mySites-files/` | duplicate of `Pages/PasswordManager/files/` |
| `mySites-databank.db` | an empty SQLite file nothing referenced |
