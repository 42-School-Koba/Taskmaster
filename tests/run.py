#!/usr/bin/env python3
"""Pruebas automáticas de Taskmaster.

	python3 tests/run.py                  todas las pruebas
	python3 tests/run.py daemon shell     solo esas suites
	python3 tests/run.py -k reload        solo las pruebas cuyo nombre contiene 'reload'
	python3 tests/run.py --valgrind       con taskmasterd y taskmasterctl bajo valgrind
	python3 tests/run.py --keep           no borra los directorios de las pruebas que fallan
	python3 tests/run.py -j 4             4 pruebas a la vez (por defecto, la mitad de los núcleos; -j 1 en orden)
"""

import argparse
import os
import sys
import time
import warnings
from concurrent.futures import ThreadPoolExecutor, as_completed

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

import harness															# noqa: E402
import test_config, test_daemon, test_reload, test_api, test_ctl, test_shell, test_robustness	# noqa: E402,F401

GREEN, RED, YELLOW, DIM, RESET = ("\033[32m", "\033[31m", "\033[33m", "\033[2m", "\033[0m") if sys.stdout.isatty() else ("",) * 5


def main():
	parser = argparse.ArgumentParser(description="Pruebas de Taskmaster")
	parser.add_argument("suites", nargs="*", help="suites a ejecutar (config, daemon, reload, api, ctl, shell, robustness)")
	parser.add_argument("-k", dest="filter", default="", help="solo las pruebas cuyo nombre contiene este texto")
	parser.add_argument("--valgrind", action="store_true", help="ejecuta taskmasterd y taskmasterctl bajo valgrind")
	parser.add_argument("--keep", action="store_true", help="no borra los directorios temporales de las pruebas que fallan")
	parser.add_argument("-j", dest="jobs", type=int, default=max(1, (os.cpu_count() or 2) // 2), help="pruebas a la vez")
	parser.add_argument("-v", "--verbose", action="store_true")
	args = parser.parse_args()

	harness.VALGRIND = args.valgrind
	harness.KEEP = args.keep
	harness.VERBOSE = args.verbose

	for binary in (harness.DAEMON_BIN, harness.CTL_BIN):
		if not os.access(binary, os.X_OK):
			print(f"{RED}No existe {binary}: ejecuta 'make' primero{RESET}")
			return 2

	suites = sorted({suite for suite, _, _ in harness.TESTS})
	unknown = [suite for suite in args.suites if suite not in suites]
	if unknown:
		print(f"{RED}Suites desconocidas: {', '.join(unknown)}. Disponibles: {', '.join(suites)}{RESET}")
		return 2

	selected = [(suite, name, function) for suite, name, function in harness.TESTS
		if (not args.suites or suite in args.suites) and args.filter in name]

	jobs = max(1, min(args.jobs, len(selected)))
	print(f"Taskmaster: {len(selected)} pruebas" + (" (valgrind)" if args.valgrind else "") + (f", {jobs} a la vez" if jobs > 1 else ""))
	failed = []
	wall = time.monotonic()

	def report(suite, name, ok, message, seconds):
		if ok:
			print(f"  {suite}/{name} {GREEN}OK{RESET} {DIM}{seconds:.1f}s{RESET}", flush=True)
		else:
			print(f"  {suite}/{name} {RED}FALLO{RESET} {DIM}{seconds:.1f}s{RESET}", flush=True)
			print("    " + message.strip().replace("\n", "\n    "), flush=True)
			failed.append(f"{suite}/{name}")

	# Cada prueba tiene su directorio, su socket y su puerto: pueden ir a la vez. Los hilos solo esperan a los procesos
	warnings.filterwarnings("ignore", category=DeprecationWarning, message=".*fork.*")	# pty.fork() con hilos: el hijo hace exec al momento
	with ThreadPoolExecutor(max_workers=jobs) as pool:
		futures = {pool.submit(harness.run_test, function): (suite, name) for suite, name, function in selected}
		for future in as_completed(futures):
			report(*futures[future], *future.result())

	total_time = time.monotonic() - wall
	print()
	if failed:
		print(f"{RED}{len(failed)} de {len(selected)} pruebas fallaron{RESET} {DIM}({total_time:.0f}s){RESET}")
		for name in failed:
			print(f"  {name}")
		return 1

	print(f"{GREEN}Las {len(selected)} pruebas pasan{RESET} {DIM}({total_time:.0f}s){RESET}")
	return 0


if __name__ == "__main__":
	sys.exit(main())
