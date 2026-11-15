<div align="center">

![System & Kernel](https://img.shields.io/badge/System-brown?style=for-the-badge)
![Job Control](https://img.shields.io/badge/Job-Control-blue?style=for-the-badge)
![Daemon Process](https://img.shields.io/badge/Daemon-Process-green?style=for-the-badge)
![C++ Language](https://img.shields.io/badge/Language-C++17-red?style=for-the-badge)

*Un daemon de control de trabajos con características similares a supervisor*

</div>

<div align="center">
  <img src="/images/W_Taskmaster.jpg">
</div>

# Taskmaster

[README in English](README.md)

`Taskmaster` es un proyecto de `42 School`: un daemon de control de trabajos al estilo de [supervisor](http://supervisord.org). Arranca programas, los mantiene vivos, los reinicia cuando mueren y permite controlarlos desde una shell, desde la línea de órdenes o desde una página web. Va más allá del enunciado: el mismo formato de configuración y el mismo comportamiento que supervisor, una API HTTP + JSON de verdad, una interfaz web con terminal, un editor de línea con modos emacs y vi, y una batería de pruebas automáticas.

Todo es C++17 con la librería estándar y POSIX: sin librerías externas.

## ✨ Características

### Daemon (`taskmasterd`)
- Daemon de verdad (doble fork, `setsid`, pidfile con bloqueo) o en primer plano con `-n`
- La máquina de estados de supervisor: `STOPPED`, `STARTING`, `RUNNING`, `BACKOFF`, `STOPPING`, `EXITED`, `FATAL`
- `startsecs`, `startretries`, `autorestart` (`true` / `false` / `unexpected`), `exitcodes`, `stopsignal`, `stopwaitsecs`, `stopasgroup`, `killasgroup`, prioridades
- `numprocs`, grupos, entorno, directorio de trabajo, umask, usuario por programa, pseudo-terminal (`tty_mode`)
- stdout / stderr a ficheros con rotación, `redirect_stderr`, syslog, limpieza de códigos ANSI
- Recarga en caliente (`SIGHUP` o `reload`): solo se toca lo que cambia, el resto conserva su pid
- Bajada de privilegios: arrancado como root con `user=` en `[taskmasterd]`, cambia a ese usuario antes de crear ningún fichero
- Servidor HTTP/1.1 + JSON en un socket UNIX y/o TCP, con autenticación (contraseña en claro o `{SHA}`), sesiones y bloqueo tras varios intentos fallidos
- Interfaz web servida por el propio daemon

### Cliente (`taskmasterctl`)
- Los comandos de `supervisorctl` y algunos más (`events`, `open`, `editor`, `history`)
- Editor de línea propio (portado de 42sh): modos emacs, vi y tonto, historial con `Ctrl+R`, anillo de cortes, deshacer, varias filas, caracteres anchos
- Completado según el contexto: comandos, programas, grupos, `grupo:*`, `programa:proceso`, señales, `stdout`/`stderr`
- `start` / `stop` / `restart` esperan a que los procesos terminen; `tail -f`, `maintail -f`
- `attach` (o `fg`): tu terminal conectado al proceso, `Ctrl+]` para soltarlo
- Modo no interactivo con códigos de salida (0 bien, 1 error, 2 no puede conectar) y órdenes por stdin

### Web
- Login, estado en vivo, filtro, selección múltiple
- Start / stop / restart, señales, clear, events, reload (con los errores de la configuración), shutdown
- Tail en vivo de cada proceso y del log del daemon
- Attach con [xterm.js](https://xtermjs.org) por WebSocket (eco local para los procesos sin terminal)
- Tema claro y oscuro, funciona en el móvil

## 🔧 Compilar

```bash
git clone https://github.com/Kobayashi82/taskmaster.git
cd taskmaster
make              # bin/taskmasterd y bin/taskmasterctl
make test         # pruebas automáticas
```

Otros objetivos: `re`, `clean`, `fclean`, `wipe`, `test-valgrind`.

## 🚀 Primeros pasos

La carpeta `etc/` tiene una configuración con un programa por cada caso del enunciado (uno que nunca arranca, uno que muere, uno que ignora `SIGTERM`, mucha salida con rotación...). Cómo usarla en la evaluación, con los comandos y la salida esperada, está en [docs/Evaluation.md](docs/Evaluation.md).

```bash
mkdir -p /tmp/taskmaster
bin/taskmasterd -c etc/taskmasterd.conf          # en segundo plano
bin/taskmasterctl -c etc/taskmasterd.conf        # shell de control
```

Web: <http://localhost:4242> (usuario `admin`, contraseña `taskmaster`).

## 🖥️ taskmasterd

```
taskmasterd [-c FICHERO] [-n] [-s] [-u USUARIO] [-m UMASK] [-d DIR] [-l LOG] [-y BYTES] [-z NUM]
            [-e NIVEL] [-j PIDFILE] [-i ID] [-q DIR] [-k] [-a NUM] [-t] [-p NUM] [-h] [-v]
```

| Opción | Descripción |
|---|---|
| `-c, --configuration` | Fichero de configuración |
| `-n, --nodaemon` | En primer plano |
| `-s, --silent` | Sin logs por stdout (en primer plano) |
| `-u, --user` | Usuario al que cambiar si arranca como root (nombre o uid) |
| `-m, --umask` | Umask del daemon y de sus procesos |
| `-d, --directory` | Directorio de trabajo |
| `-l, --logfile` / `-y, --logfile_maxbytes` / `-z, --logfile_backups` | Log del daemon y su rotación |
| `-e, --loglevel` | `debug`, `info`, `warning`, `error`, `critical` |
| `-j, --pidfile` | Pidfile (también sirve de bloqueo: una sola instancia) |
| `-i, --identifier` | Nombre de esta instancia |
| `-q, --childlogdir` | Carpeta de los logs `AUTO` de los procesos |
| `-k, --nocleanup` | Se acepta por compatibilidad con supervisor (los logs `AUTO` tienen nombre fijo y se reutilizan) |
| `-a, --minfds` / `-p, --minprocs` | Mínimo de descriptores / procesos (los sube si puede) |
| `-t, --strip_ansi` | Quita los códigos ANSI de los logs de los procesos |

Sin `-c` busca `taskmasterd.conf` en `../etc/`, `../`, `./`, `etc/`, `/etc/` y `/etc/taskmaster/`.

| Señal | Efecto |
|---|---|
| `SIGHUP` | Recarga la configuración |
| `SIGTERM`, `SIGINT`, `SIGQUIT` | Para todos los procesos (por prioridad) y termina |

## 🖥️ taskmasterctl

```
taskmasterctl [-c FICHERO] [-s URL] [-u USUARIO] [-p CONTRASEÑA] [-i] [-e emacs|vi|dumb] [ACCIÓN [ARGUMENTOS...]]
```

Sin acción abre la shell. Lee `[taskmasterctl]` de la configuración; si no existe, saca la dirección y las credenciales de `[unix_http_server]` o `[inet_http_server]`, así que con el mismo `taskmasterd.conf` basta.

| Comando | Descripción |
|---|---|
| `status [nombre...]` | Estado de todos o de algunos procesos |
| `start / stop / restart <nombre...\|all>` | Espera a que estén en marcha / parados |
| `signal <señal> <nombre...\|all>` | Envía una señal (`HUP`, `USR1`, `9`...) |
| `tail [-f] [-BYTES] <nombre> [stdout\|stderr]` | Última salida, `-f` para seguirla (`Ctrl+C` para parar) |
| `maintail [-f] [-BYTES]` | Log del daemon |
| `attach <nombre>` / `fg <nombre>` | Terminal conectado al proceso, `Ctrl+]` para soltarlo |
| `events <nombre> [cantidad]` | Cambios de estado de un proceso |
| `clear <nombre...\|all>` | Vacía los logs de procesos |
| `avail` | Programas configurados |
| `reload` / `update` | Recarga la configuración y muestra lo que cambió y los errores |
| `pid [nombre...\|all]` | Pid del daemon o de procesos |
| `shutdown` | Para todo y el daemon |
| `version`, `open <url>`, `editor [modo]`, `history [n\|-c]`, `help [comando]`, `exit` | |

Nombres: `programa` (todos sus procesos), `programa:proceso`, `grupo`, `grupo:*`, `proceso` o `all`.

Claves de `[taskmasterctl]`: `serverurl` (`unix:///ruta` o `http://host:puerto`), `username`, `password`, `prompt`, `history_file` (por defecto `~/.taskmasterctl_history`), `editor`.

## ⚙️ Configuración

El formato es el de supervisor: `[taskmasterd]`, `[program:x]`, `[group:x]`, `[include]`, `[unix_http_server]`, `[inet_http_server]` y `[taskmasterctl]`. Los comentarios empiezan por `;` o `#`. Los valores admiten comillas, escapes y variables. Los errores se muestran con su línea: un programa con errores queda desactivado y el resto sigue funcionando.

### `[taskmasterd]`

| Clave | Por defecto |
|---|---|
| `nodaemon`, `silent` | `false` |
| `user` | no cambia |
| `umask` | `022` |
| `directory` | no cambia |
| `logfile` | `taskmasterd.log` |
| `logfile_maxbytes` / `logfile_backups` / `logfile_syslog` | `50MB` / `10` / `false` |
| `loglevel` | `info` |
| `pidfile` | `taskmasterd.pid` |
| `identifier` | `taskmaster` |
| `childlogdir` | carpeta temporal |
| `strip_ansi`, `nocleanup` | `false` |
| `minfds` / `minprocs` | `1024` / `200` |
| `environment` | `CLAVE=valor, CLAVE2="valor"` para todos los procesos |

### `[program:nombre]`

| Clave | Por defecto | |
|---|---|---|
| `command` | (obligatorio) | Ruta u orden del `PATH`, con argumentos; admite globbing |
| `process_name` | `${PROGRAM_NAME}_${PROCESS_NUM:02d}` | Con `numprocs > 1` debe usar `${PROCESS_NUM}` |
| `numprocs` / `numprocs_start` | `1` / `0` | |
| `priority` | `999` | Menor arranca antes y para después |
| `autostart` | `true` | |
| `startsecs` | `1` | Segundos en marcha para darlo por arrancado |
| `startretries` | `3` | |
| `autorestart` | `unexpected` | `true`, `false` o `unexpected` |
| `exitcodes` | `0` | Códigos de salida esperados |
| `stopsignal` | `TERM` | `TERM`, `HUP`, `INT`, `QUIT`, `KILL`, `USR1`, `USR2` |
| `stopwaitsecs` | `10` | Después, `SIGKILL` |
| `stopasgroup` / `killasgroup` | `false` | La señal va a todo el grupo de procesos |
| `user` | no cambia | Solo posible como root |
| `directory` | no cambia | |
| `umask` | la del daemon | |
| `tty_mode` | `false` | Pseudo-terminal (necesario para programas interactivos) |
| `redirect_stderr` | `false` | |
| `stdout_logfile` / `stderr_logfile` | `AUTO` | Ruta, `AUTO` (en `childlogdir`) o `none` |
| `*_logfile_maxbytes` / `*_logfile_backups` / `*_logfile_syslog` | `50MB` / `10` / `false` | |
| `environment` | | Puede usar `${PROCESS_NUM}` y las demás variables |
| `serverurl` | `AUTO` | Se exporta como `TASKMASTER_SERVER_URL` |

### Otras secciones

| Sección | Claves |
|---|---|
| `[group:nombre]` | `programs` (separados por comas), `priority` |
| `[include]` | `files` (globbing, relativo al fichero) |
| `[unix_http_server]` | `file` (por defecto: socket en la carpeta temporal), `chmod` (`0700`), `chown`, `username`, `password` |
| `[inet_http_server]` | `port` (`host:puerto`, obligatorio), `username`, `password` |

`password` puede ir en claro o como `{SHA}` seguido del SHA-1 en hexadecimal.

### Ejemplo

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

Se expanden en todos los valores: el entorno del daemon más las variables de abajo.

| Sintaxis | Resultado |
|---|---|
| `$VAR`, `${VAR}` | Valor |
| `${VAR:-defecto}` / `${VAR:+valor}` | Defecto si está vacía / valor si no lo está |
| `${#VAR}` | Longitud |
| `${VAR:inicio}`, `${VAR:inicio:long}`, `${VAR: -n}`, `${VAR: -n:long}` | Subcadena |
| `${VAR:^}`, `${VAR:^^}`, `${VAR:,}`, `${VAR:,,}` | Mayúsculas / minúsculas (primera letra o todo) |
| `${VAR:~}` | Nombre de fichero (lo que va tras la última `/`) |
| `${VAR:02d}`, `${VAR:5d}`, `${VAR:x}`, `${VAR:X}`, `${VAR:#x}`, `${VAR:o}` | Formatos numéricos |

| Variables de configuración | |
|---|---|
| `HERE` | Carpeta del fichero de configuración |
| `HOST_NAME` | Nombre del equipo |
| `PROGRAM_NAME`, `GROUP_NAME`, `GROUP_NAMES`, `NUMPROCS`, `PROCESS_NUM` | Del programa que se está leyendo |

Cada proceso recibe `TASKMASTER_ENABLED`, `TASKMASTER_PROCESS_NAME` y `TASKMASTER_SERVER_URL`, y `TASKMASTER_GROUP_NAME` / `TASKMASTER_GROUP_NAMES` si pertenece a un grupo.

## 🌐 API HTTP

El daemon y el cliente hablan HTTP/1.1 + JSON; la web usa la misma API. Autenticación: `Basic` o la cookie de sesión de `/api/login`.

| Método | Ruta | |
|---|---|---|
| `GET` | `/api/status[?target=x]` | Procesos y su estado |
| `POST` | `/api/start`, `/api/stop`, `/api/restart` | `{"targets": [...], "wait": true}` |
| `POST` | `/api/signal` | `{"targets": [...], "signal": "HUP"}` |
| `POST` | `/api/clear`, `/api/reload`, `/api/shutdown` | |
| `GET` | `/api/tail?name=x&stream=stdout&follow=1` | Por trozos mientras sigue |
| `GET` | `/api/maintail?follow=1` | |
| `GET` | `/api/attach?name=x` | WebSocket: los frames binarios son el terminal |
| `GET` | `/api/history?name=x`, `/api/programs`, `/api/version`, `/api/pid` | |
| `POST` | `/api/login`, `/api/logout` | Sesión de la web |

## 🧪 Pruebas

```bash
make test                          # python3 tests/run.py
python3 tests/run.py shell api     # solo algunas suites
python3 tests/run.py -k reload     # solo las pruebas cuyo nombre contiene 'reload'
python3 tests/run.py --valgrind    # daemon y cliente bajo valgrind (errores y fugas hacen fallar la prueba)
```

78 pruebas en siete suites (`config`, `daemon`, `reload`, `api`, `ctl`, `shell`, `robustness`). Cada una arranca su propio daemon en una carpeta temporal, así que van en paralelo (`-j N`). La shell interactiva se prueba en un pseudo-terminal: completado, historial, `Ctrl+R`, `tail -f` con `Ctrl+C`, attach y `Ctrl+]`, modo vi. Solo hace falta la librería estándar de Python. Qué comprueba cada prueba está en [docs/Evaluation.md](docs/Evaluation.md#pruebas-automáticas).

## 📄 Licencia

Este proyecto está licenciado bajo la WTFPL – [Do What the Fuck You Want to Public License](http://www.wtfpl.net/about/).

---

<div align="center">

**📋 Desarrollado como parte del curriculum de 42 School 📋**

"*Porque los procesos necesitan una niñera de confianza"*

</div>
