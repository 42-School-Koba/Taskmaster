"""Robustez: configuraciones raras, recursos agotados, sockets ocupados y fugas con el tiempo."""

import os
import socket
import subprocess
import time

import harness
from harness import test, check, wait_until, slow, Daemon, DAEMON_BIN


def run_daemon(conf, seconds=2):
	"""Arranca taskmasterd en primer plano unos segundos y devuelve (código, salida)."""
	try:
		# Desde el directorio de la prueba: sin [taskmasterd] el log por defecto se crea en el directorio actual
		result = subprocess.run([DAEMON_BIN, "-n", "-c", conf], capture_output=True, text=True, timeout=slow(seconds), cwd=os.path.dirname(conf))
		return result.returncode, result.stdout + result.stderr
	except subprocess.TimeoutExpired as expired:
		output = (expired.stdout or b"") + (expired.stderr or b"")
		return None, output.decode(errors="replace") if isinstance(output, bytes) else output


def proc_fds(pid):
	return len(os.listdir(f"/proc/{pid}/fd"))


# ─── Configuración ─────────────────────────────────────────────────────────────

@test("robustness")
def config_without_taskmasterd_section(t):
	# Solo programas: [taskmasterd] usa sus valores por defecto (antes abortaba). Sin nodaemon se va a segundo plano
	d = t.daemon("[program:only]\ncommand=sleep 100\n", start=False, foreground=False)
	text = open(d.conf).read()
	start = text.index("[taskmasterd]")
	end = text.index("[unix_http_server]")
	with open(d.conf, "w") as file:
		file.write(text[:start] + text[end:])
	d.start()
	d.wait_state("only:only_00", "RUNNING")


@test("robustness")
def binary_config_rejected(t):
	d = Daemon(start=False)
	try:
		with open(d.conf, "wb") as file:
			file.write(os.urandom(4096) + b"\0")
		code, output = run_daemon(d.conf)
		check(code is not None and code != 0, f"una configuración binaria debería fallar al arrancar (código {code})")
		check("not a text file" in output, f"mensaje: {output[-300:]!r}")
		check("terminate called" not in output and "Aborted" not in output, "no debería abortar")
	finally:
		d.cleanup()


@test("robustness")
def non_ascii(t):
	d = t.daemon("""
		[program:café]
		command=bash -c 'echo "ñandú 🚀 $SALUDO"; exec sleep 100'
		environment=SALUDO="¡hola!"
	""")
	d.wait_state("café:café_00", "RUNNING")
	wait_until(lambda: "ñandú 🚀 ¡hola!" in d.read("café_00_stdout.log"), message="salida no ASCII")


@test("robustness")
def huge_config_line_numbers(t):
	# 200000 líneas: los números de línea de los errores pasan de 65535 sin darse la vuelta
	filler = "".join(f"; comentario de relleno {i}\n" for i in range(200000))
	d = t.daemon(filler + "[program:late]\ncommand=sleep 100\nstartretries=abc\n")
	line = open(d.conf).read().count("\n")
	check(f"in line {line}" in d.daemon_log(), f"el error debería estar en la línea {line}")
	d.wait_state("late:late_00", "RUNNING")


@test("robustness")
def many_programs(t):
	d = t.daemon("".join(f"[program:p{i}]\ncommand=sleep 100\nstartsecs=0\n\n" for i in range(300)))
	wait_until(lambda: sum(p["state"] == "RUNNING" for p in d.processes().values()) == 300, timeout=20, message="no arrancaron los 300")
	start = time.monotonic()
	code, output = d.ctl("status")
	check(code == 0 and output.count("RUNNING") == 300, "status de 300 procesos")
	check(time.monotonic() - start < slow(2), "status de 300 procesos debería ser rápido")


# ─── Sockets ───────────────────────────────────────────────────────────────────

@test("robustness")
def unix_socket_in_use_not_stolen(t):
	d = Daemon("[program:x]\ncommand=sleep 100\n", start=False)
	other = socket.socket(socket.AF_UNIX)
	try:
		other.bind(d.sock)
		other.listen()
		code, output = run_daemon(d.conf)
		check("another program is already listening" in output, f"mensaje: {output[-300:]!r}")
		client = socket.socket(socket.AF_UNIX)
		client.connect(d.sock)						# El socket sigue siendo del otro programa
		client.close()
	finally:
		other.close()
		d.cleanup()


@test("robustness")
def unix_socket_path_is_regular_file(t):
	d = Daemon("[program:x]\ncommand=sleep 100\n", start=False)
	try:
		with open(d.sock, "w") as file:
			file.write("keep me")
		code, output = run_daemon(d.conf)
		check("already exists and is not a socket" in output, f"mensaje: {output[-300:]!r}")
		check(open(d.sock).read() == "keep me", "no debería borrar un fichero que no es un socket")
	finally:
		d.cleanup()


@test("robustness")
def inet_port_in_use(t):
	d = t.daemon("[program:x]\ncommand=sleep 100\n", inet=True, start=False)
	other = socket.socket()
	other.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
	other.bind(("127.0.0.1", d.port))
	other.listen()
	try:
		d.start()										# El socket UNIX sigue funcionando
		d.wait_state("x:x_00", "RUNNING")
		check("Address already in use" in d.daemon_log(), "debería avisar de que el puerto está ocupado")
	finally:
		other.close()


# ─── Recursos ──────────────────────────────────────────────────────────────────

@test("robustness")
def raises_soft_fd_limit(t):
	# Límite blando de 256 y minfds=1024: cualquier usuario puede subirlo hasta el duro (como supervisor)
	if harness.VALGRIND:
		return															# valgrind baja el límite duro al blando: no se puede subir
	d = t.daemon("[program:x]\ncommand=sleep 100\n", taskmasterd="minfds=1024", limits="-Sn 256")
	d.wait_state("x:x_00", "RUNNING")
	pid = d.daemon_pid()
	limit = [line for line in open(f"/proc/{pid}/limits") if line.startswith("Max open files")][0].split()
	check(int(limit[3]) >= 1024, f"el límite blando debería ser al menos 1024: {limit}")


@test("robustness")
def fd_exhaustion_keeps_running(t):
	# Sin descriptores para todos: los que no caben fallan con un mensaje claro y el daemon sigue atendiendo
	programs = "".join(f"[program:p{i}]\ncommand=sleep 100\nstartsecs=0\nstartretries=0\n\n" for i in range(60))
	d = t.daemon(programs, taskmasterd="minfds=32", limits="-Sn 64")
	processes = wait_until(lambda: (lambda p: all(x["state"] in ("RUNNING", "FATAL") for x in p.values()) and p)(d.processes()), timeout=15, message="no terminaron de arrancar")
	states = [p["state"] for p in processes.values()]
	check("RUNNING" in states and "FATAL" in states, f"debería haber procesos en marcha y procesos sin arrancar: {set(states)}")
	check(any("Too many open files" in p["spawn_error"] for p in processes.values()), "el error debería decir 'Too many open files'")
	code, _ = d.ctl("status")
	check(code in (0, 1), "taskmasterctl debería seguir pudiendo conectarse")


@test("robustness")
def log_on_full_disk(t):
	d = t.daemon("""
		[program:spam]
		command=bash -c 'while true; do echo spam; sleep 0.01; done'
		stdout_logfile=/dev/full
	""")
	d.wait_state("spam:spam_00", "RUNNING")
	wait_until(lambda: "No space left on device" in d.daemon_log(), message="debería avisar de que no puede escribir")
	time.sleep(slow(0.5))
	check(d.state("spam:spam_00") == "RUNNING", "el proceso debería seguir")
	check(d.daemon_log().count("No space left on device") == 1, "el aviso debería salir una sola vez")


# ─── Con el tiempo ─────────────────────────────────────────────────────────────

@test("robustness")
def no_fd_leaks(t):
	d = t.daemon("""
		[program:flap]
		command=bash -c 'echo out; echo err >&2'
		startsecs=0
		autorestart=true
		numprocs=3

		[program:term]
		command=bash -c 'echo hi'
		startsecs=0
		autorestart=true
		tty_mode=true
	""")
	pid = d.daemon_pid()
	time.sleep(slow(1))
	before = proc_fds(pid)
	for _ in range(100):
		d.api("GET", "/api/status")
	for _ in range(50):									# Clientes que se van a mitad de una petición
		client = socket.socket(socket.AF_UNIX)
		client.connect(d.sock)
		client.sendall(b"GET /api/status HTTP/1.1\r\n")
		client.close()
	d.command("restart", "all")
	time.sleep(slow(3))
	after = proc_fds(pid)
	check(after <= before + 2, f"descriptores del daemon: {before} antes, {after} después")
	zombies = [p for p in os.listdir("/proc") if p.isdigit() and os.path.exists(f"/proc/{p}/stat")
		and (lambda f: f[1] == "Z" and int(f[2]) == pid)(open(f"/proc/{p}/stat").read().rsplit(")", 1)[1].split())]
	check(not zombies, f"hay procesos zombi: {zombies}")


@test("robustness")
def restart_loop_is_throttled(t):
	# Un programa que sale al momento con autorestart=true no debe reiniciarse en un bucle sin pausa
	d = t.daemon("[program:quick]\ncommand=true\nstartsecs=0\nautorestart=true\n")
	time.sleep(slow(3))
	spawns = d.daemon_log().count("spawned: 'quick_00'")
	check(0 < spawns < 30, f"{spawns} arranques en 3 segundos")


@test("robustness")
def sighup_storm(t):
	d = t.daemon("[program:a]\ncommand=sleep 100\n")
	pid = d.wait_state("a:a_00", "RUNNING")["pid"]
	for _ in range(50):
		os.kill(d.process.pid, 1)
	time.sleep(slow(1))
	check(d.ping(), "el daemon debería seguir respondiendo")
	check(d.proc("a:a_00")["pid"] == pid, "los reloads sin cambios no deberían reiniciar nada")


@test("robustness")
def name_too_long(t):
	# El log AUTO de un programa con un nombre de 300 caracteres no puede existir: error claro y el resto sigue
	name = "n" * 300
	d = t.daemon(f"[program:{name}]\ncommand=sleep 100\n\n[program:ok]\ncommand=sleep 100\n")
	check("File name too long" in d.daemon_log(), "el error debería decir 'File name too long'")
	d.wait_state("ok:ok_00", "RUNNING")
