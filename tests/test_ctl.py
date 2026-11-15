"""taskmasterctl sin terminal: órdenes sueltas, códigos de salida y órdenes por stdin."""

import os
import time

from harness import test, check, wait_until, slow, CTL_BIN

PROGRAMS = """
	[program:web]
	command=bash -c 'echo web-out; echo web-err >&2; exec sleep 100'

	[program:pool]
	command=sleep 100
	numprocs=2

	[program:idle]
	command=sleep 100
	autostart=false

	[group:services]
	programs=web,pool
"""


def ready(d):
	for name in ("web:web_00", "pool:pool_00", "pool:pool_01"):
		d.wait_state(name, "RUNNING")


@test("ctl")
def status_and_exit_codes(t):
	d = t.daemon(PROGRAMS)
	ready(d)
	code, output = d.ctl("status")
	check(code == 0, f"status debería salir con 0, salió con {code}")
	for name in ("services:web_00", "services:pool_00", "idle:idle_00", "RUNNING", "STOPPED"):	# Con grupo, como supervisor
		check(name in output, f"falta {name} en status:\n{output}")
	code, output = d.ctl("status", "ghost")
	check(code == 1 and "no such process" in output, f"status de un proceso que no existe: {code} {output!r}")
	code, output = d.ctl("-s", "unix:///no/such.sock", "status", config=False)
	check(code == 2, f"sin poder conectar debería salir con 2, salió con {code}")


@test("ctl")
def start_stop_restart(t):
	d = t.daemon(PROGRAMS)
	ready(d)
	code, output = d.ctl("start", "idle")
	check(code == 0 and "idle_00: started" in output, f"start: {code} {output!r}")
	code, output = d.ctl("stop", "services:*")
	check(code == 0 and output.count("stopped") == 3, f"stop de un grupo: {code} {output!r}")
	code, output = d.ctl("restart", "all")
	check(code == 0 and output.count("restarted") >= 3, f"restart all: {code} {output!r}")
	code, output = d.ctl("start", "ghost")
	check(code == 1 and "no such process" in output, f"start de un proceso que no existe: {code} {output!r}")
	code, output = d.ctl("start")
	check(code != 0, "start sin nombres debería fallar")


@test("ctl")
def pid_command(t):
	d = t.daemon(PROGRAMS)
	ready(d)
	code, output = d.ctl("pid")
	check(code == 0 and int(output.strip()) == d.daemon_pid(), f"pid: {output!r}")
	code, output = d.ctl("pid", "web")
	check(code == 0 and int(output.strip()) == d.proc("web:web_00")["pid"], f"pid web: {output!r}")
	code, output = d.ctl("pid", "pool")
	check(code == 0 and len(output.strip().splitlines()) == 2, f"pid pool: {output!r}")


@test("ctl")
def tail_signal_clear_events(t):
	d = t.daemon(PROGRAMS)
	ready(d)
	wait_until(lambda: "web-out" in d.read("web_00_stdout.log"), message="sin salida")
	code, output = d.ctl("tail", "web")
	check(code == 0 and "web-out" in output, f"tail: {output!r}")
	code, output = d.ctl("tail", "web", "stderr")
	check(code == 0 and "web-err" in output and "web-out" not in output, f"tail stderr: {output!r}")
	code, output = d.ctl("events", "web")
	check(code == 0 and "STARTING" in output and "RUNNING" in output, f"events: {output!r}")
	code, output = d.ctl("clear", "web")
	check(code == 0 and "cleared" in output, f"clear: {output!r}")
	code, output = d.ctl("tail", "web")
	check("web-out" not in output, f"tras clear el tail debería estar vacío: {output!r}")
	# La señal al final: web muere, se reinicia y vuelve a escribir
	code, output = d.ctl("signal", "TERM", "web")
	check(code == 0 and "signalled" in output, f"signal: {output!r}")


@test("ctl")
def avail_reload_version_help(t):
	d = t.daemon(PROGRAMS)
	code, output = d.ctl("avail")
	check(code == 0 and all(n in output for n in ("web", "pool", "idle")), f"avail: {output!r}")
	code, output = d.ctl("version")
	check(code == 0 and "taskmasterctl" in output and "taskmasterd" in output, f"version: {output!r}")
	code, output = d.ctl("help")
	check(code == 0 and all(n in output for n in ("status", "attach", "maintail", "reload")), f"help: {output!r}")
	d.write_config(PROGRAMS + "\n[program:extra]\ncommand=sleep 100\n")
	code, output = d.ctl("reload")
	check(code == 0 and "extra" in output and "added" in output, f"reload: {output!r}")
	code, output = d.ctl("nonsense")
	check(code != 0, "una orden desconocida debería fallar")


@test("ctl")
def maintail(t):
	d = t.daemon(PROGRAMS)
	ready(d)
	code, output = d.ctl("maintail", "-65536")
	check(code == 0 and "spawned: 'web_00'" in output, f"maintail: {output[-300:]!r}")


@test("ctl")
def commands_from_stdin(t):
	d = t.daemon(PROGRAMS)
	ready(d)
	code, output = d.ctl(stdin="status web\nstart idle\npid idle\n")
	check(code == 0, f"órdenes por stdin: {code} {output!r}")
	check("services:web_00" in output and "idle_00: started" in output, f"salida: {output!r}")


@test("ctl")
def server_from_inet_section_with_auth(t):
	d = t.daemon(PROGRAMS, inet=True, auth=("admin", "secret"))
	ready(d)
	# Sin [taskmasterctl]: la dirección y las credenciales salen de [unix_http_server]
	code, output = d.ctl("status")
	check(code == 0 and "services:web_00" in output, f"con la config del daemon: {code} {output!r}")
	code, output = d.ctl("-s", f"http://127.0.0.1:{d.port}", "-u", "admin", "-p", "secret", "status", config=False)
	check(code == 0 and "services:web_00" in output, f"por INET: {code} {output!r}")
	code, output = d.ctl("-s", f"http://127.0.0.1:{d.port}", "-u", "admin", "-p", "bad", "status", config=False)
	check(code != 0 and ("401" in output or "authentication" in output.lower()), f"con credenciales malas: {code} {output!r}")


@test("ctl")
def shutdown(t):
	d = t.daemon(PROGRAMS)
	ready(d)
	pid = d.proc("web:web_00")["pid"]
	code, output = d.ctl("shutdown")
	check(code == 0, f"shutdown: {code} {output!r}")
	d.process.wait(timeout=slow(15))
	check(not os.path.exists(f"/proc/{pid}"), "los procesos deberían haberse parado")
