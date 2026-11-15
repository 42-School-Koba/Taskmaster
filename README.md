<div align="center">

![System & Kernel](https://img.shields.io/badge/System-brown?style=for-the-badge)
![Job Control](https://img.shields.io/badge/Job-Control-blue?style=for-the-badge)
![Daemon Process](https://img.shields.io/badge/Daemon-Process-green?style=for-the-badge)
![C++ Language](https://img.shields.io/badge/Language-C++17-red?style=for-the-badge)

*A job-control daemon with supervisor-like features*

</div>

<div align="center">
  <img src="/images/W_Taskmaster.jpg">
</div>

# Taskmaster

[README en Español](README_es.md)

`Taskmaster` is a `42 School` project: a job-control daemon in the spirit of [supervisor](http://supervisord.org). It starts programs, keeps them alive, restarts them when they die and gives full control over them from a shell, from the command line or from a web page. It goes beyond the subject: same configuration format and behaviour as supervisor, a real HTTP + JSON API, a web interface with a terminal, a line editor with emacs and vi modes, and an automated test suite.

Everything is C++17 with the standard library and POSIX only: no external libraries.

## ✨ Features

### Daemon (`taskmasterd`)
- Real daemon (double fork, `setsid`, pidfile with lock) or foreground with `-n`
- Supervisor state machine: `STOPPED`, `STARTING`, `RUNNING`, `BACKOFF`, `STOPPING`, `EXITED`, `FATAL`
- `startsecs`, `startretries`, `autorestart` (`true` / `false` / `unexpected`), `exitcodes`, `stopsignal`, `stopwaitsecs`, `stopasgroup`, `killasgroup`, priorities
- `numprocs`, groups, environment, working directory, umask, user per program, pseudo-terminal (`tty_mode`)
- stdout / stderr to files with rotation, `redirect_stderr`, syslog, ANSI stripping
- Hot reload (`SIGHUP` or `reload`): only what changed is touched, the rest keeps its pid
- Privilege de-escalation: started as root with `user=` in `[taskmasterd]`, it switches to that user before creating any file
- HTTP/1.1 + JSON server on a UNIX socket and/or TCP, with authentication (plain or `{SHA}` password), sessions and blocking after failed logins
- Web interface served by the daemon itself

### Client (`taskmasterctl`)
- The commands of `supervisorctl` and some more (`events`, `open`, `editor`, `history`)
- Own line editor (ported from 42sh): emacs, vi and dumb modes, history with `Ctrl+R`, kill ring, undo, multi-line, wide characters
- Context-aware completion: commands, programs, groups, `group:*`, `program:process`, signals, `stdout`/`stderr`
- `start` / `stop` / `restart` wait until the processes are done; `tail -f`, `maintail -f`
- `attach` (or `fg`): your terminal connected to the process, `Ctrl+]` to detach
- Non-interactive mode with exit codes (0 ok, 1 error, 2 cannot connect) and commands from stdin

### Web
- Login, live status, filter, multi-select
- Start / stop / restart, signals, clear, events, reload (with the configuration errors), shutdown
- Live tail of every process and of the daemon log
- Attach with [xterm.js](https://xtermjs.org) through a WebSocket (local echo for processes without a terminal)
- Light and dark themes, works on mobile

## 🔧 Build

```bash
git clone https://github.com/Kobayashi82/taskmaster.git
cd taskmaster
make              # bin/taskmasterd and bin/taskmasterctl
make test         # automated tests
```

Other targets: `re`, `clean`, `fclean`, `wipe`, `test-valgrind`.

## 🚀 Quick start

The `etc/` folder has a configuration with one program for every case of the subject (one that never starts, one that dies, one that ignores `SIGTERM`, a lot of output with rotation...). How to use it in the evaluation, with the commands and the expected output, is in [docs/Evaluation.md](docs/Evaluation.md) (Spanish).

```bash
mkdir -p /tmp/taskmaster
bin/taskmasterd -c etc/taskmasterd.conf          # in the background
bin/taskmasterctl -c etc/taskmasterd.conf        # control shell
```

Web: <http://localhost:4242> (user `admin`, password `taskmaster`).

## 🖥️ taskmasterd

```
taskmasterd [-c FILE] [-n] [-s] [-u USER] [-m UMASK] [-d DIR] [-l LOGFILE] [-y BYTES] [-z NUM]
            [-e LEVEL] [-j PIDFILE] [-i ID] [-q DIR] [-k] [-a NUM] [-t] [-p NUM] [-h] [-v]
```

| Option | Description |
|---|---|
| `-c, --configuration` | Configuration file |
| `-n, --nodaemon` | Run in the foreground |
| `-s, --silent` | No logs on stdout (foreground) |
| `-u, --user` | User to switch to when started as root (name or uid) |
| `-m, --umask` | Umask of the daemon and its processes |
| `-d, --directory` | Working directory |
| `-l, --logfile` / `-y, --logfile_maxbytes` / `-z, --logfile_backups` | Daemon log and its rotation |
| `-e, --loglevel` | `debug`, `info`, `warning`, `error`, `critical` |
| `-j, --pidfile` | Pidfile (also used as a lock: only one instance) |
| `-i, --identifier` | Name of this instance |
| `-q, --childlogdir` | Folder for the `AUTO` logs of the processes |
| `-k, --nocleanup` | Accepted for compatibility with supervisor (the `AUTO` logs have fixed names and are reused) |
| `-a, --minfds` / `-p, --minprocs` | Minimum file descriptors / processes (raised if possible) |
| `-t, --strip_ansi` | Strip ANSI codes from the process logs |

Without `-c` it looks for `taskmasterd.conf` in `../etc/`, `../`, `./`, `etc/`, `/etc/` and `/etc/taskmaster/`.

| Signal | Effect |
|---|---|
| `SIGHUP` | Reload the configuration |
| `SIGTERM`, `SIGINT`, `SIGQUIT` | Stop every process (by priority) and exit |

## 🖥️ taskmasterctl

```
taskmasterctl [-c FILE] [-s URL] [-u USER] [-p PASSWORD] [-i] [-e emacs|vi|dumb] [ACTION [ARGS...]]
```

Without an action it opens the shell. It reads `[taskmasterctl]` from the configuration; if there is no such section, it takes the address and the credentials from `[unix_http_server]` or `[inet_http_server]`, so the same `taskmasterd.conf` is enough.

| Command | Description |
|---|---|
| `status [name...]` | State of all or some processes |
| `start / stop / restart <name...\|all>` | Waits until they are running / stopped |
| `signal <signal> <name...\|all>` | Send a signal (`HUP`, `USR1`, `9`...) |
| `tail [-f] [-BYTES] <name> [stdout\|stderr]` | Last output, `-f` to follow it (`Ctrl+C` to stop) |
| `maintail [-f] [-BYTES]` | Log of the daemon |
| `attach <name>` / `fg <name>` | Terminal connected to the process, `Ctrl+]` to detach |
| `events <name> [count]` | State changes of a process |
| `clear <name...\|all>` | Empty the logs of processes |
| `avail` | Configured programs |
| `reload` / `update` | Reload the configuration and show what changed and the errors |
| `pid [name...\|all]` | Pid of the daemon or of processes |
| `shutdown` | Stop everything and the daemon |
| `version`, `open <url>`, `editor [mode]`, `history [n\|-c]`, `help [command]`, `exit` | |

Names: `program` (all its processes), `program:process`, `group`, `group:*`, `process` or `all`.

`[taskmasterctl]` keys: `serverurl` (`unix:///path` or `http://host:port`), `username`, `password`, `prompt`, `history_file` (default `~/.taskmasterctl_history`), `editor`.

## ⚙️ Configuration

The format is supervisor's: `[taskmasterd]`, `[program:x]`, `[group:x]`, `[include]`, `[unix_http_server]`, `[inet_http_server]` and `[taskmasterctl]`. Comments start with `;` or `#`. Values accept quotes, escapes and variables. Errors are reported with their line: a program with errors is disabled and the rest keeps working.

### `[taskmasterd]`

| Key | Default |
|---|---|
| `nodaemon`, `silent` | `false` |
| `user` | do not switch |
| `umask` | `022` |
| `directory` | do not change |
| `logfile` | `taskmasterd.log` |
| `logfile_maxbytes` / `logfile_backups` / `logfile_syslog` | `50MB` / `10` / `false` |
| `loglevel` | `info` |
| `pidfile` | `taskmasterd.pid` |
| `identifier` | `taskmaster` |
| `childlogdir` | temporary folder |
| `strip_ansi`, `nocleanup` | `false` |
| `minfds` / `minprocs` | `1024` / `200` |
| `environment` | `KEY=value, KEY2="value"` for every process |

### `[program:name]`

| Key | Default | |
|---|---|---|
| `command` | (required) | Path or command in `PATH`, with arguments; supports globbing |
| `process_name` | `${PROGRAM_NAME}_${PROCESS_NUM:02d}` | With `numprocs > 1` it must use `${PROCESS_NUM}` |
| `numprocs` / `numprocs_start` | `1` / `0` | |
| `priority` | `999` | Lower starts first and stops last |
| `autostart` | `true` | |
| `startsecs` | `1` | Seconds running to be considered started |
| `startretries` | `3` | |
| `autorestart` | `unexpected` | `true`, `false` or `unexpected` |
| `exitcodes` | `0` | Expected exit codes |
| `stopsignal` | `TERM` | `TERM`, `HUP`, `INT`, `QUIT`, `KILL`, `USR1`, `USR2` |
| `stopwaitsecs` | `10` | Then `SIGKILL` |
| `stopasgroup` / `killasgroup` | `false` | Signal the whole process group |
| `user` | do not switch | Only possible as root |
| `directory` | do not change | |
| `umask` | the daemon's | |
| `tty_mode` | `false` | Pseudo-terminal (needed for interactive programs) |
| `redirect_stderr` | `false` | |
| `stdout_logfile` / `stderr_logfile` | `AUTO` | Path, `AUTO` (in `childlogdir`) or `none` |
| `*_logfile_maxbytes` / `*_logfile_backups` / `*_logfile_syslog` | `50MB` / `10` / `false` | |
| `environment` | | Can use `${PROCESS_NUM}` and the other variables |
| `serverurl` | `AUTO` | Exported as `TASKMASTER_SERVER_URL` |

### Other sections

| Section | Keys |
|---|---|
| `[group:name]` | `programs` (comma separated), `priority` |
| `[include]` | `files` (globbing, relative to the file) |
| `[unix_http_server]` | `file` (default: socket in the temporary folder), `chmod` (`0700`), `chown`, `username`, `password` |
| `[inet_http_server]` | `port` (`host:port`, required), `username`, `password` |

`password` can be plain text or `{SHA}` followed by the SHA-1 in hexadecimal.

### Example

```ini
[taskmasterd]
logfile=/var/log/taskmaster/taskmasterd.log
pidfile=/run/taskmasterd.pid
childlogdir=/var/log/taskmaster
user=taskmaster

[unix_http_server]
file=/run/taskmaster.sock

[inet_http_server]
port=127.0.0.1:9001
username=admin
password={SHA}e5e9fa1ba31ecd1ae84f75caaa474f3a663f05f4

[program:web]
command=/usr/bin/python3 -m http.server 80${PROCESS_NUM:02d}
process_name=web_${PROCESS_NUM:02d}
numprocs=3
directory=/srv/www
environment=PORT=80${PROCESS_NUM:02d}, MODE=production
autorestart=true
stopsignal=INT

[group:site]
programs=web
```

## 🔤 Variables

They are expanded in every value: the environment of the daemon plus the variables below.

| Syntax | Result |
|---|---|
| `$VAR`, `${VAR}` | Value |
| `${VAR:-default}` / `${VAR:+value}` | Default if empty / value if not empty |
| `${#VAR}` | Length |
| `${VAR:offset}`, `${VAR:offset:len}`, `${VAR: -n}`, `${VAR: -n:len}` | Substring |
| `${VAR:^}`, `${VAR:^^}`, `${VAR:,}`, `${VAR:,,}` | Upper / lower case (first letter or all) |
| `${VAR:~}` | File name (after the last `/`) |
| `${VAR:02d}`, `${VAR:5d}`, `${VAR:x}`, `${VAR:X}`, `${VAR:#x}`, `${VAR:o}` | Number formats |

| Configuration variables | |
|---|---|
| `HERE` | Folder of the configuration file |
| `HOST_NAME` | Host name |
| `PROGRAM_NAME`, `GROUP_NAME`, `GROUP_NAMES`, `NUMPROCS`, `PROCESS_NUM` | Of the program being read |

Every process receives `TASKMASTER_ENABLED`, `TASKMASTER_PROCESS_NAME` and `TASKMASTER_SERVER_URL`, and `TASKMASTER_GROUP_NAME` / `TASKMASTER_GROUP_NAMES` when it belongs to a group.

## 🌐 HTTP API

The daemon and the client talk HTTP/1.1 + JSON; the web page uses the same API. Authentication: `Basic` or the session cookie of `/api/login`.

| Method | Path | |
|---|---|---|
| `GET` | `/api/status[?target=x]` | Processes and their state |
| `POST` | `/api/start`, `/api/stop`, `/api/restart` | `{"targets": [...], "wait": true}` |
| `POST` | `/api/signal` | `{"targets": [...], "signal": "HUP"}` |
| `POST` | `/api/clear`, `/api/reload`, `/api/shutdown` | |
| `GET` | `/api/tail?name=x&stream=stdout&follow=1` | Chunked while it follows |
| `GET` | `/api/maintail?follow=1` | |
| `GET` | `/api/attach?name=x` | WebSocket: binary frames are the terminal |
| `GET` | `/api/history?name=x`, `/api/programs`, `/api/version`, `/api/pid` | |
| `POST` | `/api/login`, `/api/logout` | Web session |

## 🧪 Tests

```bash
make test                          # python3 tests/run.py
python3 tests/run.py shell api     # only some suites
python3 tests/run.py -k reload     # only the tests whose name contains 'reload'
python3 tests/run.py --valgrind    # daemon and client under valgrind (errors and leaks fail the test)
```

78 tests in seven suites (`config`, `daemon`, `reload`, `api`, `ctl`, `shell`, `robustness`). Each one starts its own daemon in a temporary folder, so they run in parallel (`-j N`). The interactive shell is tested in a pseudo-terminal: completion, history, `Ctrl+R`, `tail -f` with `Ctrl+C`, attach and `Ctrl+]`, vi mode. Only the Python standard library is needed. What each test checks is in [docs/Evaluation.md](docs/Evaluation.md#pruebas-automáticas).

## 📄 License

This project is licensed under the WTFPL – [Do What the Fuck You Want to Public License](http://www.wtfpl.net/about/).

---

<div align="center">

**📋 Developed as part of the 42 School curriculum 📋**

"*Because processes need a reliable babysitter"*

</div>
