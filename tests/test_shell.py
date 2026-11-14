"""La shell interactiva de taskmasterctl en un pseudo-terminal."""

import os
import re

from harness import test, check, wait_until, slow

PROGRAMS = """
	[program:manual]
	command=sleep 100
	autostart=false

	[program:clock]
	command=bash -c 'while true; do echo tick-$SECONDS; sleep 0.3; done'

	[program:shell]
	command=bash --norc -i
	tty_mode=true
	stopsignal=HUP
	environment=PS1="inner$ "
"""

PROMPT = "taskmaster> "
UP, ENTER, TAB = "\x1b[A", "\r", "\t"


def open_shell(t, *args):
	d = t.daemon(PROGRAMS)
	d.wait_state("clock:clock_00", "RUNNING")
	d.wait_state("shell:shell_00", "RUNNING")
	term = d.pty(*args)
	term.expect(PROMPT, timeout=10)
	return d, term


def close(term):
	term.sendline("exit")
	status = term.wait_exit()
	term.close()
	return status


@test("shell")
def starts_with_status_and_exits(t):
	d, term = open_shell(t)
	check("clock:clock_00" in term.text and "RUNNING" in term.text, "al arrancar debería mostrar status")
	check(close(term) == 0, "exit debería salir con 0")


@test("shell")
def tab_completes_commands_and_processes(t):
	d, term = open_shell(t)
	term.send("rest" + TAB)
	term.expect("restart")
	term.send("\x15")												# Ctrl+U borra la línea
	term.settle()
	term.send("start man" + TAB + ENTER)
	term.expect("manual_00: started", timeout=10)
	check(d.state("manual:manual_00") == "RUNNING", "start completado con Tab no arrancó el proceso")
	close(term)


@test("shell")
def double_tab_lists_options(t):
	d, term = open_shell(t)
	term.send("st" + TAB + TAB)
	term.expect(re.compile(r"start\s+status\s+stop|status\s+start|start.*\n?.*stop"))
	term.send("\x15")
	close(term)


@test("shell")
def history_arrows_and_reverse_search(t):
	d, term = open_shell(t)
	term.sendline("pid")
	term.expect(PROMPT)
	term.sendline("avail")
	term.expect(PROMPT)
	term.settle()
	term.send(UP + UP + ENTER)										# pid otra vez
	term.expect(re.compile(r"\n\d+\n"))
	term.expect(PROMPT)
	term.settle()
	term.send("\x12" + "ava")										# Ctrl+R
	term.expect("avail")
	term.send(ENTER)
	term.expect("sleep 100")
	close(term)
	history = d.read(".taskmasterctl_history")
	check("pid" in history and "avail" in history, f"el historial no se guardó: {history!r}")


@test("shell")
def start_waits(t):
	d, term = open_shell(t)
	term.sendline("start manual")
	term.expect("manual_00: started", timeout=10)
	check(d.state("manual:manual_00") == "RUNNING", "al terminar start el proceso debería estar en RUNNING")
	close(term)


@test("shell")
def tail_follow_and_ctrl_c(t):
	d, term = open_shell(t)
	term.sendline("tail -f clock")
	term.expect("tick-")
	term.expect("tick-")
	term.send("\x03")												# Ctrl+C
	term.expect(PROMPT)
	term.sendline("pid")
	term.expect(re.compile(r"\n\d+\n"))
	close(term)


@test("shell")
def attach_and_detach(t):
	d, term = open_shell(t)
	term.sendline("attach shell")
	term.expect("inner$")
	term.sendline("echo hello-$((6*7))")
	term.expect("hello-42")
	term.send("\x1d")												# Ctrl+]
	term.expect(PROMPT)
	check(d.state("shell:shell_00") == "RUNNING", "soltar el attach no debería parar el proceso")
	close(term)


@test("shell")
def vi_mode(t):
	d, term = open_shell(t, "-e", "vi")
	term.send("pidXX")
	term.send("\x1b")												# modo normal
	term.send("xx")													# borra las dos X
	term.send(ENTER)
	term.expect(re.compile(r"\n\d+\n"))
	close(term)


@test("shell")
def unknown_command(t):
	d, term = open_shell(t)
	term.sendline("frobnicate")
	term.expect("frobnicate")
	term.expect(PROMPT)
	check(re.search(r"unknown|not found|invalid", term.text, re.IGNORECASE), "debería avisar de la orden desconocida")
	close(term)


@test("shell")
def ctrl_d_exits(t):
	d, term = open_shell(t)
	term.send("\x04")
	check(term.wait_exit() == 0, "Ctrl+D en una línea vacía debería salir con 0")
	term.close()
