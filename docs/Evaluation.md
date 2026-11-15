# Guía de evaluación

Cada punto de la hoja de evaluación con la opción de configuración que lo cubre, los comandos para demostrarlo y la salida esperada. Al final, cómo pasar las pruebas automáticas y qué comprueba cada una.

Todo se hace con `etc/taskmasterd.conf`, que tiene un programa por cada caso. Los pids, fechas y tiempos de las salidas cambian en cada ejecución.

## Preparación

```bash
git clone <repositorio> taskmaster && cd taskmaster
make
mkdir -p /tmp/taskmaster                         # logs, pidfile y socket de la configuración de defensa
bin/taskmasterd -c etc/taskmasterd.conf          # arranca en segundo plano (-n para verlo en primer plano)
bin/taskmasterctl -c etc/taskmasterd.conf        # abre la shell de control
```

En una segunda terminal conviene seguir el log del daemon:

```bash
tail -f /tmp/taskmaster/taskmasterd.log
```

A partir de aquí, las líneas con `taskmaster>` se escriben en la shell de `taskmasterctl` y las líneas con `$` en una terminal normal. Las órdenes de la shell también se pueden lanzar sueltas: `bin/taskmasterctl -c etc/taskmasterd.conf status`.

### Programas de la configuración

| Programa | Para qué está |
|---|---|
| `sleeper` | Proceso normal: start/stop/restart y `kill -9` a mano |
| `clock` | Escribe la hora cada segundo (tail y reload) |
| `worker` ×3 (grupo `workers` con `sleeper`) | `numprocs`, grupos, una variable distinta por proceso |
| `never_starts` | El comando falla siempre: acaba en `FATAL` |
| `dies_early` | Muere antes de `startsecs`: `BACKOFF` y luego `FATAL` |
| `manual` | `autostart=false` |
| `expected_exit` / `unexpected_exit` | `autorestart=unexpected` con salida esperada / inesperada |
| `always` / `never` | `autorestart=true` / `false` |
| `ignores_term` | Ignora `SIGTERM`: a los 3 segundos recibe `SIGKILL` |
| `custom_signal` | Se para con `SIGUSR1` |
| `with_children` | `stopasgroup`: los hijos mueren con él |
| `chatty` | Mucha salida y rotación del log |
| `split_output` / `redirected` / `discarded` | stdout y stderr a ficheros distintos / juntos / descartados |
| `environment` | Variables de entorno, directorio de trabajo y umask |
| `shell` | Bash con terminal, para `attach` |

---

## Preliminares

| Punto | Respuesta |
|---|---|
| Hay entrega en el repositorio | Sí |
| Funciones prohibidas | C++17 con la librería estándar y POSIX. Ninguna librería externa: el parser de la configuración, el editor de línea, HTTP, JSON y WebSocket están hechos a mano. La web carga xterm.js desde un CDN en el navegador; no forma parte del código compilado |
| Sin segfaults ni cierres inesperados | Las 79 pruebas pasan también bajo valgrind sin errores ni fugas (`make test-valgrind`) |

---

## Tests basics

### Shell de control

La hoja pide una shell que permita arrancar, parar y reiniciar. `taskmasterctl` es esa shell (como `supervisorctl`), con edición de línea, historial (flechas y `Ctrl+R`) y completado con Tab.

```
taskmaster> help
taskmaster> status
taskmaster> stop sleeper
sleeper_00: stopped
taskmaster> start sleeper
sleeper_00: started
taskmaster> restart sleeper
sleeper_00: restarted
taskmaster> status workers:*
workers:worker_00   RUNNING   pid 3868008, uptime 0:00:14
workers:worker_01   RUNNING   pid 3868017, uptime 0:00:14
workers:worker_02   RUNNING   pid 3868020, uptime 0:00:14
workers:sleeper_00  RUNNING   pid 3886616, uptime 0:00:01
```

`start`, `stop` y `restart` esperan a que el proceso termine de arrancar (pasado `startsecs`) o de pararse, y entonces responden. También se puede probar el completado: `rest` + Tab escribe `restart`, `start ma` + Tab escribe `manual`, y Tab dos veces lista las opciones.

Lo que pide el PDF a la shell:

| Pide | Orden |
|---|---|
| Ver el estado de todos los programas | `status` |
| Start / stop / restart | `start`, `stop`, `restart` (nombre, `programa:*`, `grupo:*` o `all`) |
| Recargar la configuración sin parar el programa | `reload` |
| Parar el programa principal | `shutdown` |

### Fichero de configuración

El formato es el de supervisor (tipo INI). El daemon la carga al arrancar y `status` muestra todos los programas:

```
taskmaster> status
always:always_00                    RUNNING   pid 3880765, uptime 0:00:03
chatty:chatty_00                    STOPPED   Not started
clock:clock_00                      RUNNING   pid 3867931, uptime 0:00:12
custom_signal:custom_signal_00      RUNNING   pid 3867936, uptime 0:00:12
dies_early:dies_early_00            FATAL     Exited too quickly (process log may have details)
discarded:discarded_00              RUNNING   pid 3867950, uptime 0:00:12
environment:environment_00          RUNNING   pid 3867960, uptime 0:00:12
expected_exit:expected_exit_00      EXITED    Nov 15 12:45 AM
ignores_term:ignores_term_00        RUNNING   pid 3867966, uptime 0:00:12
manual:manual_00                    STOPPED   Not started
never:never_00                      EXITED    Nov 15 12:45 AM
never_starts:never_starts_00        FATAL     Exited too quickly (process log may have details)
redirected:redirected_00            RUNNING   pid 3867987, uptime 0:00:12
shell:shell_00                      RUNNING   pid 3867993, uptime 0:00:12
workers:sleeper_00                  RUNNING   pid 3867995, uptime 0:00:12
split_output:split_output_00        RUNNING   pid 3867999, uptime 0:00:12
unexpected_exit:unexpected_exit_00  RUNNING   pid 3880812, uptime 0:00:03
with_children:with_children_00      RUNNING   pid 3868007, uptime 0:00:12
workers:worker_00                   RUNNING   pid 3868008, uptime 0:00:12
workers:worker_01                   RUNNING   pid 3868017, uptime 0:00:12
workers:worker_02                   RUNNING   pid 3868020, uptime 0:00:12
```

Un error en la configuración se muestra con su línea y solo desactiva ese programa. Para verlo, añade un programa con `command=/no/existe` y haz `reload` (ver [Hot-reload](#hot-reload)).

### Logging

Todo va a `/tmp/taskmaster/taskmasterd.log` (`logfile` en `[taskmasterd]`), y también se puede ver con `maintail` o `maintail -f` desde la shell. Los eventos que pide la hoja:

| Evento | Línea del log |
|---|---|
| Arranque del daemon | `INFO Taskmasterd: started with pid 3867920` |
| Programa arrancado | `INFO spawned: 'sleeper_00' with pid 3886616` |
| Arranque confirmado (`startsecs`) | `INFO success: sleeper_00 entered RUNNING state, process has stayed up for > than 1 seconds (startsecs)` |
| Programa parado | `INFO stopped: sleeper_00 (terminated by SIGTERM)` |
| Salida inesperada | `INFO exited: sleeper_00 (terminated by SIGKILL; not expected)` |
| Salida esperada | `INFO exited: expected_exit_00 (exit status 0; expected)` |
| Abandono tras demasiados intentos | `INFO gave up: never_starts_00 entered FATAL state, too many start retries too quickly` |
| Muerto con `SIGKILL` tras `stopwaitsecs` | `WARN killing 'ignores_term_00' (3867966) with SIGKILL` |
| Recarga | `INFO Signal: SIGHUP received. Reloading configuration` / `INFO configuration reloaded successfully` |
| Apagado | `INFO Taskmasterd: shutting down, stopping all processes` / `INFO Taskmasterd: closed` |

Un reinicio aparece como `stopped` seguido de `spawned`.

### Hot-reload

Con `SIGHUP` o con `reload` desde la shell. Solo se toca lo que cambia: lo demás conserva su pid.

1. Apunta los pids actuales:

   ```
   taskmaster> pid all
   ```

2. Edita `etc/taskmasterd.conf`:
   - En `[program:worker]`, `numprocs=3` → `numprocs=5`.
   - En `[program:clock]`, cambia `tick` por `TICK` en el `command`.
   - Borra la sección `[program:never]`.
   - Añade al final:

     ```ini
     [program:newcomer]
     command=sleep infinity
     ```

3. Recarga:

   ```
   taskmaster> reload
   newcomer: added
   clock: changed
   worker: changed
   never: removed
   ```

4. Comprueba con `pid all` o `status`:
   - `worker_00`, `worker_01` y `worker_02` tienen el mismo pid que antes; aparecen `worker_03` y `worker_04`.
   - `clock` tiene un pid nuevo y `tail clock` muestra `TICK`.
   - `never` ya no aparece; `newcomer` está en `RUNNING`.
   - Todos los demás (`sleeper`, `shell`, `redirected`...) siguen con su pid.

5. Lo mismo con la señal:

   ```bash
   $ kill -HUP $(cat /tmp/taskmaster/taskmasterd.pid)
   ```

   En el log: `Signal: SIGHUP received. Reloading configuration` y, si no ha cambiado nada, `Taskmasterd: reload finished, no changes`.

6. Con un error: añade `[program:broken]` con `command=/no/existe` y haz `reload`. El resto se aplica y sale:

   ```
   error: [program:broken] command: must be a valid executable (line N)
   error: [program:broken] program 'broken' is disabled due to configuration errors (line N)
   ```

---

## Opciones de configuración

| Pregunta de la hoja | Opción | Programa |
|---|---|---|
| Comando para lanzar el programa | `command` | todos |
| Número de procesos | `numprocs` (+ `process_name`) | `worker` |
| Arrancar al inicio o no | `autostart` | `manual` |
| Reiniciar siempre, nunca o en salidas inesperadas | `autorestart=true/false/unexpected` | `always`, `never`, `unexpected_exit` |
| Códigos de salida esperados | `exitcodes` | `expected_exit`, `unexpected_exit` |
| Tiempo para darlo por arrancado | `startsecs` | `dies_early` |
| Reintentos antes de abandonar | `startretries` | `never_starts`, `dies_early` |
| Señal de parada | `stopsignal` | `custom_signal` |
| Espera antes de matarlo | `stopwaitsecs` | `ignores_term` |
| Redirigir o descartar stdout/stderr | `stdout_logfile`, `stderr_logfile`, `redirect_stderr`, `none` | `split_output`, `redirected`, `discarded` |
| Variables de entorno | `environment` | `environment`, `worker` |
| Directorio de trabajo | `directory` | `environment` |
| Umask | `umask` | `environment` |

### `command`

```ini
[program:sleeper]
command=sleep infinity
```

```
taskmaster> status sleeper
workers:sleeper_00  RUNNING   pid 3867995, uptime 0:00:12
```

```bash
$ ps -o pid,cmd -p $(bin/taskmasterctl -c etc/taskmasterd.conf pid sleeper)
    PID CMD
3867995 sleep infinity
```

### `numprocs`

```ini
[program:worker]
command=bash -c 'echo "worker $TASK_ID up"; exec sleep infinity'
process_name=${PROGRAM_NAME}_${PROCESS_NUM:02d}
numprocs=3
environment=TASK_ID=${PROCESS_NUM}
```

```
taskmaster> status worker
workers:worker_00   RUNNING   pid 3868008, uptime 0:00:14
workers:worker_01   RUNNING   pid 3868017, uptime 0:00:14
workers:worker_02   RUNNING   pid 3868020, uptime 0:00:14
taskmaster> tail worker:worker_01
worker 1 up
```

Si matas uno, solo se reinicia ese.

### `autostart`

`manual` tiene `autostart=false`: sigue parado hasta que se arranca a mano.

```
taskmaster> status manual
manual:manual_00    STOPPED   Not started
taskmaster> start manual
manual_00: started
```

### `autorestart`

| Programa | Configuración | Qué pasa |
|---|---|---|
| `always` | `autorestart=true`, sale con 0 cada 3 s | Se reinicia siempre |
| `never` | `autorestart=false`, sale con 1 | Se queda en `EXITED` |
| `unexpected_exit` | `autorestart=unexpected`, sale con 3, `exitcodes=0,2` | Se reinicia (3 no es esperado) |
| `expected_exit` | `autorestart=unexpected`, sale con 0, `exitcodes=0` | Se queda en `EXITED` |

```
taskmaster> events always
2026-11-15 00:45:44  STARTING
2026-11-15 00:45:45  RUNNING
2026-11-15 00:45:47  EXITED    exit code 0
2026-11-15 00:45:47  STARTING
2026-11-15 00:45:48  RUNNING
2026-11-15 00:45:50  EXITED    exit code 0
...
taskmaster> status never expected_exit unexpected_exit
never:never_00                      EXITED    Nov 15 12:48 AM
expected_exit:expected_exit_00      EXITED    Nov 15 12:48 AM
unexpected_exit:unexpected_exit_00  STARTING  pid 4144395
```

En el log se ve la diferencia: `exited: expected_exit_00 (exit status 0; expected)` frente a `exited: unexpected_exit_00 (exit status 3; not expected)`.

### `exitcodes`

El mismo ejemplo: `unexpected_exit` sale con 3 y tiene `exitcodes=0,2`, así que su salida es inesperada y se reinicia. Si cambias a `exitcodes=0,2,3` y haces `reload`, pasa a quedarse en `EXITED`.

### `startsecs`

`dies_early` tiene `startsecs=5` y muere a los 2 segundos: nunca llega a `RUNNING`.

```
taskmaster> status dies_early
dies_early:dies_early_00            BACKOFF   Exited too quickly (process log may have details)
```

y al agotar los reintentos:

```
dies_early:dies_early_00            FATAL     Exited too quickly (process log may have details)
```

Los programas normales tienen `startsecs=1`: pasan un segundo en `STARTING` y después el log dice `success: ... has stayed up for > than 1 seconds (startsecs)`. `start` espera ese tiempo antes de responder.

### `startretries`

`never_starts` ejecuta `false`, con `startretries=3`: 1 intento más 3 reintentos, y después `FATAL`.

```bash
$ grep never_starts /tmp/taskmaster/taskmasterd.log | cut -c25-
INFO spawned: 'never_starts_00' with pid ...
INFO exited: never_starts_00 (exit status 1; not expected)
INFO spawned: 'never_starts_00' with pid ...
INFO exited: never_starts_00 (exit status 1; not expected)
INFO spawned: 'never_starts_00' with pid ...
INFO exited: never_starts_00 (exit status 1; not expected)
INFO spawned: 'never_starts_00' with pid ...
INFO exited: never_starts_00 (exit status 1; not expected)
INFO gave up: never_starts_00 entered FATAL state, too many start retries too quickly
```

### `stopsignal`

`custom_signal` tiene `stopsignal=USR1` y un `trap` que solo responde a esa señal:

```
taskmaster> stop custom_signal
custom_signal_00: stopped
taskmaster> tail custom_signal
got USR1, bye
```

En el log: `stopped: custom_signal_00 (exit status 0)`, sin `SIGKILL`.

### `stopwaitsecs`

`ignores_term` ignora `SIGTERM` y tiene `stopwaitsecs=3`: `stop` tarda 3 segundos y luego lo mata.

```
taskmaster> stop ignores_term
ignores_term_00: stopped                       (a los 3 segundos)
```

```
WARN killing 'ignores_term_00' (3867966) with SIGKILL
INFO stopped: ignores_term_00 (terminated by SIGKILL)
```

`with_children` muestra `stopasgroup`: al pararlo también mueren los `sleep` que lanzó.

```bash
$ pgrep -P $(bin/taskmasterctl -c etc/taskmasterd.conf pid with_children)
4140632
4140633
$ bin/taskmasterctl -c etc/taskmasterd.conf stop with_children
with_children_00: stopped
$ ps -p 4140632,4140633                                                       # ya no existen
    PID TTY          TIME CMD
```

### Redirigir o descartar stdout/stderr

```bash
$ tail -2 /tmp/taskmaster/split.out.log        # split_output: stdout_logfile
to stdout
to stdout
$ tail -2 /tmp/taskmaster/split.err.log        # split_output: stderr_logfile
to stderr
to stderr
$ tail -4 /tmp/taskmaster/redirected.log       # redirected: redirect_stderr=true
out
err
out
err
$ ls /tmp/taskmaster | grep discarded          # discarded: stdout_logfile=none, no hay fichero
```

`tail <programa>` y `tail <programa> stderr` muestran lo mismo desde la shell.

### `environment`, `directory` y `umask`

```ini
[program:environment]
command=bash -c 'echo "GREETING=$GREETING"; echo "MODE=$MODE"; echo "pwd=$(pwd)"; echo "umask=$(umask)"; touch file_from_env; ls -l file_from_env; exec sleep infinity'
directory=/tmp/taskmaster
umask=027
environment=GREETING="hello world",MODE=defense
```

```bash
$ cat /tmp/taskmaster/environment.log
GREETING=hello world
MODE=defense
pwd=/tmp/taskmaster
umask=0027
-rw-r----- 1 kobay kobay 0 Nov 15 00:45 file_from_env
```

Con umask `027` el fichero queda en `640` (`-rw-r-----`). También se puede comprobar en vivo:

```bash
$ P=$(bin/taskmasterctl -c etc/taskmasterd.conf pid environment)
$ tr '\0' '\n' < /proc/$P/environ | grep -E "GREETING|MODE"
$ readlink /proc/$P/cwd
$ grep Umask /proc/$P/status
```

---

## Tests

### Matar un proceso supervisado

```
taskmaster> pid sleeper
3886616
```

```bash
$ kill -9 3886616
```

```
taskmaster> status sleeper
workers:sleeper_00  RUNNING   pid 3889924, uptime 0:00:02
```

```
INFO exited: sleeper_00 (terminated by SIGKILL; not expected)
INFO spawned: 'sleeper_00' with pid 3889924
INFO success: sleeper_00 entered RUNNING state, process has stayed up for > than 1 seconds (startsecs)
```

### Un proceso que solo da error

`never_starts` y `dies_early` (ver [`startretries`](#startretries) y [`startsecs`](#startsecs)): acaban en `FATAL` con `gave up: ... too many start retries too quickly`.

### Otras pruebas para intentar romperlo

| Prueba | Qué se espera |
|---|---|
| Mucha salida: `start chatty` | `chatty.log` rota a 1MB con 3 copias (`chatty.log.1` a `.3`); el daemon sigue respondiendo |
| `kill -9` repetido a un `worker` | Vuelve cada vez; los otros no se tocan |
| `restart all` | Todos se reinician por prioridad |
| `stop all` y luego `start all` | Todo para y vuelve |
| Configuración rota en un `reload` | Error con su línea; lo demás sigue igual |
| Borrar la configuración y hacer `reload` | `error: no configuration file could be loaded`; no cambia nada |
| Segunda instancia: `bin/taskmasterd -c etc/taskmasterd.conf` | `Error: another taskmasterd instance is already running` |
| Matar el cliente con `Ctrl+C` o cerrar la terminal | El daemon sigue como si nada |
| `kill -TERM` al daemon | Para todos los procesos (los que ignoran `SIGTERM`, con `SIGKILL`) y termina |
| Varios clientes a la vez | Cada uno ve lo mismo |
| `stdout_logfile=/dev/full` (disco lleno) | Un aviso `No space left on device` en el log; el proceso sigue |
| Otro programa escuchando en el socket o el puerto | Error claro; no le roba el socket ni borra nada |
| Una configuración binaria o sin `[taskmasterd]` | Error "not a text file" / valores por defecto; nunca un cierre inesperado |
| Cientos de programas, o quedarse sin descriptores (`ulimit -n`) | Los que no caben quedan en `FATAL` con "Too many open files"; el daemon sigue respondiendo |

---

## Bonus

La hoja da un punto por cada bonus (attach cuenta por dos).

### Cliente/servidor

`taskmasterd` es un daemon de verdad (doble fork, `setsid`, pidfile con bloqueo) y `taskmasterctl` habla con él por un socket UNIX o TCP, con HTTP/1.1 + JSON, como `supervisord` y `supervisorctl`.

```bash
$ ps -o pid,ppid,sid,cmd -p $(cat /tmp/taskmaster/taskmasterd.pid)    # otra sesión y otro padre: no depende de la terminal
$ bin/taskmasterctl -s http://localhost:4242 -u admin -p taskmaster status   # por TCP
$ bin/taskmasterctl -s unix:///tmp/taskmaster/taskmaster.sock status         # por socket UNIX
```

Cerrar el cliente no afecta al daemon, y se pueden conectar varios clientes a la vez.

### Attach (cuenta por 2)

```
taskmaster> attach shell
taskmaster$ echo hola
hola
taskmaster$ top                # programas a pantalla completa, cambio de tamaño de la ventana incluido
```

`Ctrl+]` suelta el proceso y vuelve a la shell, y el proceso sigue corriendo (`status shell`). Se puede volver a hacer `attach shell` y la sesión sigue donde estaba. Lo mismo desde la web, con el botón Attach.

### Bajada de privilegios

Hace falta arrancar como root. Con `user` en `[taskmasterd]` (o `-u`), el daemon cambia a ese usuario antes de crear el log, el pidfile y los sockets.

```bash
$ sudo bin/taskmasterd -c etc/taskmasterd.conf -u $USER
$ grep privileges /tmp/taskmaster/taskmasterd.log
INFO Taskmasterd: privileges dropped to user kobay (uid: 1000, gid: 1000)
$ ps -o user,pid,cmd -p $(cat /tmp/taskmaster/taskmasterd.pid)          # ya no es root
```

Sin root no puede cambiar de usuario y lo dice:

```bash
$ bin/taskmasterd -n -c etc/taskmasterd.conf -u root
[ERRO] in line N	[taskmasterd] user: cannot drop privileges to 'root', not running as root
```

Un programa con otro `user` solo puede lanzarse si el daemon sigue siendo root; si no, da un error de configuración.

### Logging avanzado: syslog

Con `logfile_syslog=true` en `[taskmasterd]` el log del daemon va también a syslog, y con `stdout_logfile_syslog=true` / `stderr_logfile_syslog=true` va la salida de un programa:

```bash
$ journalctl -t taskmasterd -f
Nov 15 00:46:48 host taskmasterd[3965873]: say_00 stdout: hola-syslog-42
Nov 15 00:46:49 host taskmasterd[3965873]: success: say_00 entered RUNNING state, ...
```

### Otros extras

- **Web**: <http://localhost:4242> (usuario `admin`, contraseña `taskmaster`). Estado en vivo, start/stop/restart, señales, reload con los errores, tail en vivo y attach con xterm.js.
- **Editor de línea propio** (portado de 42sh): modos emacs, vi (`-e vi`) y tonto, historial con `Ctrl+R`, completado según el contexto.
- **Más comandos**: `signal`, `tail -f`, `maintail -f`, `events`, `clear`, `avail`, `pid`.
- **Variables con modificadores** en la configuración: `${VAR:-defecto}`, `${PROCESS_NUM:02d}`, `${VAR:^^}`...
- **Pruebas automáticas**: la siguiente sección.

---

## Pruebas automáticas

```bash
make test                          # las 79 pruebas, en paralelo (unos 16 segundos)
make test-valgrind                 # igual, con taskmasterd y taskmasterctl bajo valgrind (alrededor de un minuto)
python3 tests/run.py daemon shell  # solo esas suites
python3 tests/run.py -k reload     # solo las pruebas cuyo nombre contiene 'reload'
python3 tests/run.py -j 1          # una a una
python3 tests/run.py --keep        # no borra el directorio de las pruebas que fallan, para mirar sus logs
```

Solo hace falta Python 3 (librería estándar) y, para `--valgrind`, valgrind. Cada prueba arranca su propio `taskmasterd` en un directorio temporal (`/tmp/tm-test-*`), con su configuración, su socket y su puerto, así que pueden ir varias a la vez. Al terminar lo para con `shutdown` y comprueba que termina. Con `--valgrind`, cualquier error o fuga del daemon o de un cliente hace fallar la prueba.

Salida:

```
Taskmaster: 79 pruebas, 8 a la vez
  config/help_and_version OK 0.0s
  daemon/autostart OK 2.0s
  ...
Las 79 pruebas pasan (11s)
```

Si una falla, muestra por qué y termina con código 1.

| Fichero | Qué contiene |
|---|---|
| `tests/run.py` | Lanza las pruebas y muestra el resultado |
| `tests/harness.py` | El arnés: daemon temporal, `taskmasterctl`, la API por el socket UNIX, un pseudo-terminal para la shell, un cliente WebSocket y valgrind |
| `tests/test_*.py` | Las pruebas, una suite por fichero |

### `config`: configuración y opciones

| Prueba | Comprueba |
|---|---|
| `help_and_version` | `-h` y `-v` salen con 0 y muestran la ayuda y la versión |
| `invalid_option` | Una opción desconocida da error |
| `missing_config_file` | Una configuración que no existe da error con "No such file or directory" |
| `config_in_read_only_directory` | Una configuración en un directorio sin escritura (como `/etc`) se carga |
| `errors_have_line_numbers` | Los valores inválidos (`startretries=abc`, `stopsignal=NOPE`) dan error con la línea, y el resto funciona |
| `repeated_process_names` | Dos procesos con el mismo nombre desactivan el programa |
| `supervisor_defaults` | Valores por defecto como supervisor: `autostart=true`, `startsecs=1` |
| `include_section` | `[include]` carga los ficheros de `conf.d/*.conf` |
| `group_targets` | `stop grupo:*` para todos los programas del grupo |

### `daemon`: el ciclo de vida de los procesos

| Prueba | Comprueba |
|---|---|
| `autostart` | `autostart=true` arranca solo y `autostart=false` espera a `start` |
| `startsecs_starting_then_running` | Pasa por `STARTING` y no llega a `RUNNING` antes de `startsecs` |
| `never_starts_goes_fatal` | Un comando que falla siempre hace 1 + `startretries` intentos y acaba en `FATAL` |
| `dies_before_startsecs_backoff` | Morir antes de `startsecs` lleva a `BACKOFF` y luego a `FATAL` |
| `command_not_found_disables_program` | Un ejecutable que no existe desactiva el programa con un error en el log |
| `autorestart_unexpected` | Con `unexpected`, una salida esperada no se reinicia y una inesperada sí |
| `autorestart_true_and_false` | `true` reinicia siempre; `false` nunca |
| `manual_kill_restarts` | `kill -9` a mano: vuelve a arrancar y el log dice "not expected" |
| `stopwaitsecs_sends_sigkill` | Un proceso que ignora `SIGTERM` recibe `SIGKILL` a los `stopwaitsecs` |
| `custom_stopsignal` | `stopsignal=USR1` llega al proceso y no hace falta `SIGKILL` |
| `stopasgroup_kills_children` | Con `stopasgroup` mueren también los hijos del proceso |
| `daemon_sigterm_stops_everything` | `SIGTERM` al daemon para todos los procesos y lo cierra |
| `numprocs_names_and_env` | `numprocs`, `numprocs_start`, `process_name` y `${PROCESS_NUM}` en `environment` |
| `environment_directory_umask` | Variables, directorio de trabajo y umask (el fichero creado queda en 640) |
| `stdout_stderr_logs` | stdout y stderr separados, `redirect_stderr` y `stdout_logfile=none` |
| `log_rotation` | El log rota a `stdout_logfile_maxbytes` y guarda `stdout_logfile_backups` copias |
| `tty_mode` | Con `tty_mode` el proceso tiene un terminal; sin él, no |
| `signal_command` | `signal HUP` llega al proceso y este sigue corriendo |
| `background_mode_and_pidfile` | Sin `-n` se va a segundo plano, en otra sesión, y el pidfile tiene su pid |
| `second_instance_refused` | Una segunda instancia con el mismo pidfile se niega a arrancar |

### `reload`: recarga en caliente

| Prueba | Comprueba |
|---|---|
| `reload_only_touches_changes` | Programa añadido, cambiado, quitado y `numprocs` aumentado: lo que no cambia conserva su pid |
| `reload_by_sighup` | `SIGHUP` recarga igual que `reload` |
| `reload_reduces_numprocs` | Bajar `numprocs` para los que sobran y no toca los demás |
| `reload_with_errors_keeps_the_rest` | Un programa roto da error con su línea y los demás siguen igual |
| `removed_program_comes_back` | Una configuración sin programas los quita todos, y al volver a ponerlos arrancan |
| `reload_without_file_changes_nothing` | Si la configuración ha desaparecido, el reload falla y no cambia nada |

### `api`: servidor HTTP y web

| Prueba | Comprueba |
|---|---|
| `authentication` | Sin credenciales o con contraseña incorrecta, 401; con las buenas, 200 |
| `too_many_failed_logins` | Tras 5 intentos fallidos bloquea con 429, incluso con la contraseña buena |
| `sha_password` | Una contraseña en `{SHA}` acepta la contraseña en claro |
| `web_page_and_session` | La web se sirve con cabeceras de seguridad; login, cookie de sesión y logout |
| `post_requires_json` | Un POST que no es JSON se rechaza (protección contra CSRF) |
| `errors_and_not_found` | 404, 405, proceso desconocido y señal inválida |
| `start_waits_until_running` | `start` responde cuando ha pasado `startsecs` y el proceso está en `RUNNING` |
| `start_reports_fatal` | `start` de un proceso que no arranca devuelve error |
| `tail_follow` | `tail -f` va mandando líneas nuevas mientras está abierto |
| `attach_websocket` | Attach por WebSocket: rechaza otro origen; lo tecleado llega, vuelve y cambia el tamaño del terminal |

### `ctl`: `taskmasterctl` sin terminal

| Prueba | Comprueba |
|---|---|
| `status_and_exit_codes` | `status` sale con 0; con un proceso que no existe, 1; sin poder conectar, 2 |
| `start_stop_restart` | `start`, `stop grupo:*`, `restart all` y los errores |
| `pid_command` | `pid` del daemon, de un proceso y de un programa con varios |
| `tail_signal_clear_events` | `tail` (stdout y stderr), `signal`, `events` y `clear` |
| `avail_reload_version_help` | `avail`, `version`, `help`, `reload` y una orden desconocida |
| `maintail` | El log del daemon |
| `commands_from_stdin` | Varias órdenes por stdin |
| `server_from_inet_section_with_auth` | Sin `[taskmasterctl]` usa la sección del servidor; por TCP con usuario y contraseña |
| `shutdown` | `shutdown` para el daemon y sus procesos |

### `robustness`: casos límite y recursos

| Prueba | Comprueba |
|---|---|
| `config_without_taskmasterd_section` | Una configuración con solo programas arranca con los valores por defecto |
| `binary_config_rejected` | Un fichero binario da el error "not a text file" en vez de abortar |
| `non_ascii` | Nombres, variables y salida con caracteres no ASCII |
| `huge_config_line_numbers` | Una configuración de 200000 líneas: los errores llevan su línea real |
| `many_programs` | 300 programas arrancan y `status` responde rápido |
| `unix_socket_in_use_not_stolen` | Si otro programa escucha en el socket, error y el socket sigue siendo suyo |
| `unix_socket_path_is_regular_file` | Si en la ruta del socket hay un fichero normal, error y no se borra |
| `inet_port_in_use` | Con el puerto ocupado avisa y el socket UNIX sigue funcionando |
| `raises_soft_fd_limit` | Sube el límite blando de descriptores hasta `minfds` sin ser root |
| `fd_exhaustion_keeps_running` | Sin descriptores para todos: los que no caben fallan con "Too many open files" y el daemon sigue atendiendo |
| `log_on_full_disk` | Con `/dev/full` como log avisa una vez y el proceso sigue |
| `no_fd_leaks` | Tras reinicios, peticiones y clientes que se cortan, el daemon no pierde descriptores ni deja zombis |
| `restart_loop_is_throttled` | Un programa que sale al momento con `autorestart=true` no se reinicia en un bucle sin pausa |
| `sighup_storm` | 50 `SIGHUP` seguidos: sigue respondiendo y no reinicia nada |
| `name_too_long` | Un nombre de 300 caracteres da "File name too long" y el resto sigue |

### `shell`: la shell interactiva en un pseudo-terminal

| Prueba | Comprueba |
|---|---|
| `starts_with_status_and_exits` | Muestra `status` al abrirse y `exit` sale con 0 |
| `tab_completes_commands_and_processes` | Tab completa comandos (`rest` → `restart`) y procesos (`start man` → `manual`) |
| `double_tab_lists_options` | Doble Tab lista las opciones |
| `history_arrows_and_reverse_search` | Flechas, `Ctrl+R` y el historial guardado en `~/.taskmasterctl_history` |
| `start_waits` | `start` espera a que el proceso esté en marcha |
| `tail_follow_and_ctrl_c` | `tail -f` sigue la salida y `Ctrl+C` vuelve a la shell |
| `attach_and_detach` | `attach` a una bash: lo tecleado llega; `Ctrl+]` vuelve y el proceso sigue |
| `vi_mode` | Modo vi: `Esc` y `x` borran caracteres |
| `unknown_command` | Una orden desconocida avisa y la shell sigue |
| `ctrl_d_exits` | `Ctrl+D` en una línea vacía sale con 0 |
