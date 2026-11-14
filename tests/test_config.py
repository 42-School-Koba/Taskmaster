"""La configuración: opciones de la línea de órdenes, errores y valores por defecto."""

import os
import subprocess

from harness import test, check, slow, DAEMON_BIN


def run_daemon(*args, cwd=None):
	result = subprocess.run([DAEMON_BIN] + list(args), capture_output=True, text=True, timeout=slow(10), cwd=cwd)
	return result.returncode, result.stdout + result.stderr


@test("config")
def help_and_version(t):
	code, output = run_daemon("-h")
	check(code == 0 and "--configuration" in output, f"-h: {code} {output[:200]!r}")
	code, output = run_daemon("-v")
	check(code == 0 and output.strip(), f"-v: {code} {output!r}")


@test("config")
def invalid_option(t):
	code, output = run_daemon("--no-such-option")
	check(code != 0, "una opción desconocida debería fallar")


@test("config")
def missing_config_file(t):
	code, output = run_daemon("-n", "-c", "/no/such/taskmasterd.conf")
	check(code != 0, "una configuración que no existe debería fallar")
	check("No such file or directory" in output, f"mensaje: {output!r}")


@test("config")
def config_in_read_only_directory(t):
	d = t.daemon("[program:x]\ncommand=sleep 100\n", start=False)
	ro = d.path("ro")
	os.mkdir(ro)
	os.rename(d.conf, os.path.join(ro, "taskmasterd.conf"))
	d.conf = os.path.join(ro, "taskmasterd.conf")
	os.chmod(ro, 0o555)
	try:
		d.start()
		d.wait_state("x:x_00", "RUNNING")
	finally:
		os.chmod(ro, 0o755)


@test("config")
def errors_have_line_numbers(t):
	d = t.daemon("""
		[program:bad_number]
		command=sleep 100
		startretries=abc

		[program:bad_signal]
		command=sleep 100
		stopsignal=NOPE

		[program:good]
		command=sleep 100
	""")
	log = d.daemon_log()
	check("[program:bad_number] startretries" in log, "falta el error de startretries")
	check("[program:bad_signal] stopsignal" in log, "falta el error de stopsignal")
	check("in line" in log, "los errores deberían llevar el número de línea")
	d.wait_state("good:good_00", "RUNNING")


@test("config")
def repeated_process_names(t):
	d = t.daemon("""
		[program:dup]
		command=sleep 100
		numprocs=2
		process_name=same

		[program:fine]
		command=sleep 100
		numprocs=2
	""")
	processes = d.processes()
	check(not any(name.startswith("dup:") for name in processes), f"dup no debería cargarse: {sorted(processes)}")
	check("'same' is repeated" in d.daemon_log(), "falta el error de nombre repetido")
	check({"fine:fine_00", "fine:fine_01"} <= set(processes), f"fine debería tener dos procesos: {sorted(processes)}")


@test("config")
def supervisor_defaults(t):
	d = t.daemon("""
		[program:defaults]
		command=sleep 100
	""")
	proc = d.proc("defaults:defaults_00")
	check(proc["autostart"] is True, "autostart debería ser true por defecto")
	check(proc["state"] == "STARTING", "con startsecs=1 por defecto debería empezar en STARTING")
	d.wait_state("defaults:defaults_00", "RUNNING")


@test("config")
def include_section(t):
	d = t.daemon("""
		[include]
		files=conf.d/*.conf
	""", start=False)
	os.mkdir(d.path("conf.d"))
	with open(d.path("conf.d/extra.conf"), "w") as file:
		file.write("[program:included]\ncommand=sleep 100\n")
	d.start()
	d.wait_state("included:included_00", "RUNNING")


@test("config")
def group_targets(t):
	d = t.daemon("""
		[program:a]
		command=sleep 100

		[program:b]
		command=sleep 100

		[group:pair]
		programs=a,b
	""")
	d.wait_state("a:a_00", "RUNNING")
	d.wait_state("b:b_00", "RUNNING")
	results = d.command("stop", "pair:*")
	check(sorted(r["name"] for r in results) == ["a_00", "b_00"], f"stop pair:* debería parar los dos: {results}")
	check(d.state("a:a_00") == "STOPPED" and d.state("b:b_00") == "STOPPED", "deberían estar parados")
