# Configuración de defensa

`taskmasterd.conf` tiene un programa por cada caso que pide el enunciado. Los logs y el socket van a `/tmp/taskmaster`.

```bash
make
mkdir -p /tmp/taskmaster
bin/taskmasterd -c etc/taskmasterd.conf          # en segundo plano (-n para verlo en primer plano)
bin/taskmasterctl -c etc/taskmasterd.conf        # shell de control
```

Web: <http://localhost:4242>, usuario `admin`, contraseña `taskmaster`.

## Programas

| Programa | Qué demuestra | Qué se ve |
|---|---|---|
| `sleeper` | Proceso normal; `kill -9` a mano | `kill -9 $(bin/taskmasterctl -c etc/taskmasterd.conf pid sleeper)`: sale como inesperado y vuelve a arrancar |
| `clock` | Salida continua | `tail -f clock`, el tail de la web y `/tmp/taskmaster/clock.log` |
| `worker` ×3 + grupo `workers` | `numprocs`, `process_name`, variables por proceso, grupos | `status workers:*`, `stop workers:*`, `restart workers:worker_01` |
| `never_starts` | El comando termina al momento | `startretries=3` reintentos y acaba en `FATAL` |
| `dies_early` | Muere antes de `startsecs` | `BACKOFF` dos veces y luego `FATAL`; `tail dies_early stderr` muestra `crash` |
| `manual` | `autostart=false` | `STOPPED` hasta hacer `start manual` |
| `expected_exit` | `exitcodes=0` y `autorestart=unexpected` con salida esperada | Se queda en `EXITED` |
| `unexpected_exit` | La misma política con una salida inesperada (código 3) | Se reinicia cada 3 segundos |
| `always` | `autorestart=true` | Sale y se reinicia siempre (`events always`) |
| `never` | `autorestart=false` | Sale con 1 y se queda en `EXITED` |
| `ignores_term` | `stopwaitsecs` | `stop ignores_term` tarda 3 segundos y el log dice `killing ... with SIGKILL` |
| `custom_signal` | `stopsignal=USR1` | `stop custom_signal` sale con código 0 y escribe `got USR1, bye` |
| `with_children` | `stopasgroup` / `killasgroup` | Al pararlo no quedan `sleep` huérfanos (`pgrep -f "sleep infinity"`) |
| `chatty` | Mucha salida y rotación | `start chatty`: `/tmp/taskmaster/chatty.log` rota a 1MB con 3 copias |
| `split_output` | stdout y stderr en ficheros distintos | `split.out.log` y `split.err.log` |
| `redirected` | `redirect_stderr=true` | stdout y stderr juntos en `redirected.log` |
| `discarded` | `stdout_logfile=none` | No se crea ningún fichero de log |
| `environment` | `environment`, `directory` y `umask` | `environment.log`: las variables, `pwd=/tmp/taskmaster`, `umask=0027` y un fichero con permisos `-rw-r-----` |
| `shell` | `tty_mode` y attach | `attach shell` (Ctrl+] para soltarlo) o Attach en la web |

## Recarga en caliente

Con el daemon en marcha, edita `taskmasterd.conf` y haz `reload` en `taskmasterctl` (o `kill -HUP` al daemon). Solo se tocan los programas que cambian:

- `numprocs=3` → `numprocs=5` en `worker`: aparecen `worker_03` y `worker_04`, y los tres primeros siguen con el mismo pid.
- Cambiar el `command` de `clock`: solo se reinicia `clock`.
- Borrar la sección de `never`: se para y desaparece.
- Añadir un programa nuevo: arranca si tiene `autostart=true`.
- Un error, como `command=/no/existe`: el resto se aplica y `reload` muestra el error con su línea.

## Otras pruebas útiles

```bash
bin/taskmasterctl -c etc/taskmasterd.conf status         # devuelve 0, 1 si hay algún error, 2 si no conecta
bin/taskmasterctl -c etc/taskmasterd.conf maintail -f    # log del daemon en vivo
bin/taskmasterctl -c etc/taskmasterd.conf signal HUP clock
bin/taskmasterctl -c etc/taskmasterd.conf shutdown
```
