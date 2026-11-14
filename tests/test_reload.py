"""Recarga en caliente: solo cambia lo que cambia en la configuración."""

import os
import signal
import time

from harness import test, check, wait_until, slow

BASE = """
	[program:stable]
	command=sleep 100

	[program:changing]
	command=sleep 100

	[program:leaving]
	command=sleep 100

	[program:pool]
	command=sleep 100
	numprocs=2
"""


def pids(d):
	return {name: proc["pid"] for name, proc in d.processes().items()}


def start_all(d):
	for name in list(d.processes()):
		d.wait_state(name, "RUNNING")
	return pids(d)


@test("reload")
def reload_only_touches_changes(t):
	d = t.daemon(BASE)
	before = start_all(d)

	d.write_config(BASE.replace("[program:changing]\n\tcommand=sleep 100", "[program:changing]\n\tcommand=sleep 200")
		.replace("[program:leaving]\n\tcommand=sleep 100\n", "")
		.replace("numprocs=2", "numprocs=3") + "\n[program:arriving]\ncommand=sleep 100\n")
	status, result = d.api("POST", "/api/reload")
	check(status == 200 and result["ok"], f"reload: {status} {result}")
	check(result["added"] == ["arriving"], f"added: {result['added']}")
	check(sorted(result["changed"]) == ["changing", "pool"], f"changed: {result['changed']}")
	check(result["removed"] == ["leaving"], f"removed: {result['removed']}")

	wait_until(lambda: "leaving:leaving_00" not in d.processes(), message="leaving sigue en status")
	d.wait_state("arriving:arriving_00", "RUNNING")
	d.wait_state("pool:pool_02", "RUNNING")
	after = pids(d)
	check(after["stable:stable_00"] == before["stable:stable_00"], "stable no debería reiniciarse")
	check(after["pool:pool_00"] == before["pool:pool_00"] and after["pool:pool_01"] == before["pool:pool_01"], "los procesos que ya tenía pool no deberían reiniciarse")
	wait_until(lambda: d.proc("changing:changing_00")["pid"] not in (0, before["changing:changing_00"]), message="changing no se reinició")
	check(not os.path.exists(f"/proc/{before['leaving:leaving_00']}"), "leaving debería estar parado")


@test("reload")
def reload_by_sighup(t):
	d = t.daemon("[program:one]\ncommand=sleep 100\n")
	d.wait_state("one:one_00", "RUNNING")
	d.write_config("[program:one]\ncommand=sleep 100\n\n[program:two]\ncommand=sleep 100\n")
	os.kill(d.process.pid, signal.SIGHUP)
	d.wait_state("two:two_00", "RUNNING", "STARTING")


@test("reload")
def reload_reduces_numprocs(t):
	d = t.daemon("[program:pool]\ncommand=sleep 100\nnumprocs=3\n")
	before = start_all(d)
	d.write_config("[program:pool]\ncommand=sleep 100\nnumprocs=1\n")
	d.api("POST", "/api/reload")
	wait_until(lambda: set(d.processes()) == {"pool:pool_00"}, message=f"deberían quedar solo pool_00: {sorted(d.processes())}")
	check(d.proc("pool:pool_00")["pid"] == before["pool:pool_00"], "pool_00 no debería reiniciarse")


@test("reload")
def reload_with_errors_keeps_the_rest(t):
	d = t.daemon("[program:good]\ncommand=sleep 100\n")
	pid = d.wait_state("good:good_00", "RUNNING")["pid"]
	d.write_config("[program:good]\ncommand=sleep 100\n\n[program:broken]\ncommand=/no/such/binary\n")
	status, result = d.api("POST", "/api/reload")
	check(status == 200 and result["ok"], f"reload: {result}")
	messages = [e["message"] for e in result["errors"]]
	check(any("must be a valid executable" in m for m in messages), f"errores: {messages}")
	check(all(e["line"] > 0 for e in result["errors"]), "los errores deberían llevar la línea")
	check(d.proc("good:good_00")["pid"] == pid, "good no debería reiniciarse")


@test("reload")
def removed_program_comes_back(t):
	d = t.daemon("[program:a]\ncommand=sleep 100\nstopwaitsecs=5\n")
	d.wait_state("a:a_00", "RUNNING")
	d.write_config("")
	d.api("POST", "/api/reload")
	wait_until(lambda: "a:a_00" not in d.processes(), message="a debería desaparecer")
	d.write_config("[program:a]\ncommand=sleep 100\nstopwaitsecs=5\n")
	d.api("POST", "/api/reload")
	d.wait_state("a:a_00", "RUNNING")


@test("reload")
def reload_without_file_changes_nothing(t):
	d = t.daemon("[program:a]\ncommand=sleep 100\n")
	pid = d.wait_state("a:a_00", "RUNNING")["pid"]
	os.rename(d.conf, d.conf + ".moved")
	try:
		status, result = d.api("POST", "/api/reload")
		check(status == 200 and result["ok"] is False, f"sin fichero el reload debería fallar: {result}")
		check(d.proc("a:a_00")["pid"] == pid, "a no debería tocarse")
	finally:
		os.rename(d.conf + ".moved", d.conf)
