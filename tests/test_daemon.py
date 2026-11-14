"""El daemon: estados, arranque, reinicio, parada, salida de los procesos y modo daemon."""

import os
import re
import signal
import stat
import time

from harness import test, check, wait_until, slow, Failure


# ─── Arranque ──────────────────────────────────────────────────────────────────

@test("daemon")
def autostart(t):
	d = t.daemon("""
		[program:auto]
		command=sleep 100
		autostart=true
		startsecs=1

		[program:manual]
		command=sleep 100
		autostart=false
	""")
	d.wait_state("auto:auto_00", "RUNNING")
	check(d.state("manual:manual_00") == "STOPPED", "manual debería seguir en STOPPED")
	results = d.command("start", "manual")
	check(results[0]["ok"], f"start manual: {results}")
	check(d.state("manual:manual_00") == "RUNNING", "manual debería estar en RUNNING tras start")


@test("daemon")
def startsecs_starting_then_running(t):
	d = t.daemon("""
		[program:slow]
		command=sleep 100
		startsecs=2
	""")
	# startsecs es tiempo real: se mide desde el arranque del proceso, no con las esperas alargadas de valgrind
	proc = d.proc("slow:slow_00")
	check(proc["state"] == "STARTING", "debería empezar en STARTING")
	running = d.wait_state("slow:slow_00", "RUNNING", timeout=4)
	check(time.time() - running["start"] >= 2, "no debería pasar a RUNNING antes de startsecs=2")


@test("daemon")
def never_starts_goes_fatal(t):
	d = t.daemon("""
		[program:bad]
		command=false
		startsecs=1
		startretries=3
	""")
	d.wait_state("bad:bad_00", "FATAL", timeout=15)
	spawns = d.daemon_log().count("spawned: 'bad_00'")
	check(spawns == 4, f"1 intento + 3 reintentos = 4 arranques, hubo {spawns}")


@test("daemon")
def dies_before_startsecs_backoff(t):
	d = t.daemon("""
		[program:early]
		command=bash -c 'sleep 1; exit 1'
		startsecs=3
		startretries=1
	""")
	d.wait_state("early:early_00", "BACKOFF", timeout=6)
	d.wait_state("early:early_00", "FATAL", timeout=10)


@test("daemon")
def command_not_found_disables_program(t):
	d = t.daemon("""
		[program:ghost]
		command=/no/such/binary

		[program:ok]
		command=sleep 100
	""")
	check("ghost:ghost_00" not in d.processes(), "un programa con un ejecutable que no existe no debería cargarse")
	check("must be a valid executable" in d.daemon_log(), "falta el error del ejecutable en el log")
	d.wait_state("ok:ok_00", "RUNNING")


# ─── Reinicio ──────────────────────────────────────────────────────────────────

@test("daemon")
def autorestart_unexpected(t):
	d = t.daemon("""
		[program:expected]
		command=bash -c 'sleep 1.5; exit 0'
		startsecs=1
		autorestart=unexpected
		exitcodes=0

		[program:unexpected]
		command=bash -c 'sleep 1.5; exit 3'
		startsecs=1
		autorestart=unexpected
		exitcodes=0
	""")
	first = d.wait_state("unexpected:unexpected_00", "RUNNING")["pid"]
	d.wait_state("expected:expected_00", "EXITED", timeout=6)
	wait_until(lambda: d.proc("unexpected:unexpected_00")["pid"] not in (0, first), timeout=6, message="unexpected no se reinició")
	time.sleep(slow(1.5))
	check(d.state("expected:expected_00") == "EXITED", "expected no debería reiniciarse")


@test("daemon")
def autorestart_true_and_false(t):
	d = t.daemon("""
		[program:always]
		command=bash -c 'sleep 1.2'
		startsecs=1
		autorestart=true

		[program:never]
		command=bash -c 'sleep 1.2; exit 1'
		startsecs=1
		autorestart=false
	""")
	first = d.wait_state("always:always_00", "RUNNING")["pid"]
	wait_until(lambda: d.proc("always:always_00")["pid"] not in (0, first), timeout=6, message="always no se reinició")
	d.wait_state("never:never_00", "EXITED", timeout=6)
	time.sleep(slow(1.5))
	check(d.state("never:never_00") == "EXITED", "never no debería reiniciarse")


@test("daemon")
def manual_kill_restarts(t):
	d = t.daemon("""
		[program:victim]
		command=sleep 100
		startsecs=1
		autorestart=unexpected
	""")
	pid = d.wait_state("victim:victim_00", "RUNNING")["pid"]
	os.kill(pid, signal.SIGKILL)
	wait_until(lambda: d.proc("victim:victim_00")["pid"] not in (0, pid) and d.state("victim:victim_00") == "RUNNING", timeout=6, message="no volvió a arrancar tras kill -9")
	check("terminated by SIGKILL; not expected" in d.daemon_log(), "el log debería decir que la salida fue inesperada")


# ─── Parada ────────────────────────────────────────────────────────────────────

@test("daemon")
def stopwaitsecs_sends_sigkill(t):
	d = t.daemon("""
		[program:stubborn]
		command=bash -c 'trap "" TERM; while true; do sleep 0.2; done'
		startsecs=1
		stopwaitsecs=2
	""")
	d.wait_state("stubborn:stubborn_00", "RUNNING")
	start = time.monotonic()
	results = d.command("stop", "stubborn")
	elapsed = time.monotonic() - start
	check(results[0]["ok"], f"stop: {results}")
	check(1.8 <= elapsed < slow(5), f"debería tardar unos 2 segundos (stopwaitsecs), tardó {elapsed:.1f}")
	check("with SIGKILL" in d.daemon_log(), "el log debería decir que lo mató con SIGKILL")


@test("daemon")
def custom_stopsignal(t):
	d = t.daemon("""
		[program:usr1]
		command=bash -c 'trap "echo got-usr1; exit 0" USR1; while true; do sleep 0.2; done'
		startsecs=1
		stopsignal=USR1
		stopwaitsecs=5
	""")
	d.wait_state("usr1:usr1_00", "RUNNING")
	start = time.monotonic()
	d.command("stop", "usr1")
	check(time.monotonic() - start < slow(2), "con USR1 debería pararse enseguida")
	check("got-usr1" in d.read("usr1_00_stdout.log"), "el proceso no recibió SIGUSR1")
	check("with SIGKILL" not in d.daemon_log(), "no debería haber hecho falta SIGKILL")


@test("daemon")
def stopasgroup_kills_children(t):
	d = t.daemon("""
		[program:family]
		command=bash -c 'sleep 100 & sleep 100 & wait'
		startsecs=1
		stopasgroup=true
		killasgroup=true
	""")
	pid = d.wait_state("family:family_00", "RUNNING")["pid"]
	children = wait_until(lambda: [int(c) for c in open(f"/proc/{pid}/task/{pid}/children").read().split()], message="sin hijos")
	d.command("stop", "family")
	time.sleep(slow(0.3))
	alive = [c for c in children if os.path.exists(f"/proc/{c}") and "zombie" not in open(f"/proc/{c}/status").read()]
	check(not alive, f"quedaron hijos vivos: {alive}")


@test("daemon")
def daemon_sigterm_stops_everything(t):
	d = t.daemon("""
		[program:a]
		command=sleep 100
		numprocs=2
		process_name=a_${PROCESS_NUM}
	""")
	pids = [d.wait_state(f"a:a_{n}", "RUNNING")["pid"] for n in (0, 1)]
	os.kill(d.process.pid, signal.SIGTERM)
	d.process.wait(timeout=slow(10))
	check(d.process.returncode in (0, 128 + signal.SIGTERM), f"código de salida {d.process.returncode}")
	check(not any(os.path.exists(f"/proc/{pid}") for pid in pids), "los procesos siguen vivos tras SIGTERM al daemon")


# ─── Procesos ──────────────────────────────────────────────────────────────────

@test("daemon")
def numprocs_names_and_env(t):
	d = t.daemon("""
		[program:worker]
		command=bash -c 'echo "num=$NUM name=$TASKMASTER_PROCESS_NAME"; exec sleep 100'
		process_name=${PROGRAM_NAME}_${PROCESS_NUM:02d}
		numprocs=3
		numprocs_start=5
		environment=NUM=${PROCESS_NUM}
	""")
	for n in (5, 6, 7):
		d.wait_state(f"worker:worker_{n:02d}", "RUNNING", "STARTING")
		wait_until(lambda: f"num={n} name=worker_{n:02d}" in d.read(f"worker_{n:02d}_stdout.log"), message=f"salida de worker_{n:02d}")
	check(len(d.processes()) == 3, f"debería haber 3 procesos: {sorted(d.processes())}")


@test("daemon")
def environment_directory_umask(t):
	d = t.daemon("""
		[program:env]
		command=bash -c 'echo "greeting=$GREETING"; echo "pwd=$(pwd)"; umask; touch made; exec sleep 100'
		directory=$HERE/work
		umask=027
		environment=GREETING="hello world"
	""", start=False)
	os.mkdir(d.path("work"))
	d.start()
	output = wait_until(lambda: "0027" in d.read("env_00_stdout.log") and d.read("env_00_stdout.log"), message="sin salida")
	check("greeting=hello world" in output, f"falta la variable: {output!r}")
	check(f"pwd={d.path('work')}" in output, f"directorio incorrecto: {output!r}")
	mode = stat.S_IMODE(os.stat(d.path("work/made")).st_mode)
	check(mode == 0o640, f"con umask 027 el fichero debería tener 640, tiene {oct(mode)}")


@test("daemon")
def stdout_stderr_logs(t):
	d = t.daemon("""
		[program:split]
		command=bash -c 'echo to-out; echo to-err >&2; exec sleep 100'

		[program:joined]
		command=bash -c 'echo to-out; echo to-err >&2; exec sleep 100'
		redirect_stderr=true

		[program:none]
		command=bash -c 'echo nobody; exec sleep 100'
		stdout_logfile=none
	""")
	wait_until(lambda: "to-err" in d.read("split_00_stderr.log"), message="stderr de split")
	check("to-err" not in d.read("split_00_stdout.log"), "stderr no debería ir al log de stdout")
	wait_until(lambda: "to-out" in d.read("joined_00_stdout.log") and "to-err" in d.read("joined_00_stdout.log"), message="redirect_stderr")
	d.wait_state("none:none_00", "RUNNING", "STARTING")
	check(not os.path.exists(d.path("none_00_stdout.log")), "con stdout_logfile=none no debería crearse el fichero")


@test("daemon")
def log_rotation(t):
	d = t.daemon("""
		[program:chatty]
		command=bash -c 'for i in $(seq 1 400); do head -c 3000 /dev/zero | tr "\\0" x; echo; done; exec sleep 100'
		stdout_logfile_maxbytes=100KB
		stdout_logfile_backups=2
	""")
	wait_until(lambda: os.path.exists(d.path("chatty_00_stdout.log.2")), message="no rotó dos veces")
	check(not os.path.exists(d.path("chatty_00_stdout.log.3")), "con backups=2 no debería existir .3")
	check(os.path.getsize(d.path("chatty_00_stdout.log.1")) <= 100 * 1024, "el log rotado pasa del límite")


@test("daemon")
def tty_mode(t):
	d = t.daemon("""
		[program:term]
		command=bash -c 'tty; stty size; exec sleep 100'
		tty_mode=true

		[program:pipe]
		command=bash -c 'tty; exec sleep 100'
	""")
	output = wait_until(lambda: d.read("term_00_stdout.log"), message="sin salida")
	check("/dev/pts/" in output, f"con tty_mode debería tener terminal: {output!r}")
	wait_until(lambda: "not a tty" in d.read("pipe_00_stdout.log"), message="sin tty_mode no debería tener terminal")


@test("daemon")
def signal_command(t):
	d = t.daemon("""
		[program:hup]
		command=bash -c 'trap "echo got-hup" HUP; while true; do sleep 0.2; done'
		startsecs=1
	""")
	d.wait_state("hup:hup_00", "RUNNING")
	status, body = d.api("POST", "/api/signal", {"targets": ["hup"], "signal": "HUP"})
	check(status == 200 and body["results"][0]["ok"], f"signal: {body}")
	wait_until(lambda: "got-hup" in d.read("hup_00_stdout.log"), message="no recibió SIGHUP")
	check(d.state("hup:hup_00") == "RUNNING", "debería seguir corriendo")


# ─── Modo daemon ───────────────────────────────────────────────────────────────

@test("daemon")
def background_mode_and_pidfile(t):
	d = t.daemon("""
		[program:bg]
		command=sleep 100
	""", foreground=False)
	check(d.process.returncode == 0, f"el proceso que lanza el daemon debería salir con 0, salió con {d.process.returncode}")
	pid = int(open(d.pidfile).read().strip())
	check(pid == d.daemon_pid(), "el pidfile no tiene el pid del daemon")
	check(os.getsid(pid) != os.getsid(0), "el daemon debería estar en otra sesión (setsid)")
	d.wait_state("bg:bg_00", "RUNNING", "STARTING")


@test("daemon")
def second_instance_refused(t):
	d = t.daemon("""
		[program:one]
		command=sleep 100
	""")
	import subprocess
	from harness import DAEMON_BIN
	result = subprocess.run([DAEMON_BIN, "-n", "-c", d.conf], capture_output=True, text=True, timeout=slow(10))
	check(result.returncode != 0, "una segunda instancia con el mismo pidfile debería fallar")
	check("already running" in result.stdout + result.stderr, f"mensaje inesperado: {result.stdout + result.stderr!r}")
	check(d.ping(), "la primera instancia debería seguir funcionando")
