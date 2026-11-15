"""Arnés de pruebas de Taskmaster: solo la librería estándar de Python.

Cada prueba crea su propio taskmasterd en un directorio temporal (Daemon) y habla con él
con taskmasterctl, con la API por el socket UNIX o con un pseudo-terminal (Pty).
"""

import base64
import errno
import fcntl
import glob
import http.client
import json
import os
import pty
import re
import select
import signal
import socket
import struct
import subprocess
import tempfile
import termios
import textwrap
import time
import traceback

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
DAEMON_BIN = os.path.join(ROOT, "bin", "taskmasterd")
CTL_BIN = os.path.join(ROOT, "bin", "taskmasterctl")

VALGRIND = False			# run.py --valgrind
VERBOSE = False				# run.py -v
KEEP = False				# run.py --keep: no borra los directorios temporales

ANSI = re.compile(r"\x1b\[[0-9;?]*[ -/]*[@-~]|\x1b\][^\x07\x1b]*(\x07|\x1b\\)|\x1b[()][0-9A-Za-z]|\x1b[=>]|[\x01\x02]")


def strip_ansi(text):
	return ANSI.sub("", text)


class Failure(AssertionError):
	pass


def check(condition, message):
	if not condition:
		raise Failure(message)


def wait_until(predicate, timeout=10.0, interval=0.1, message="timeout"):
	"""Repite predicate() hasta que devuelve algo verdadero. Con valgrind todo va más lento."""
	if VALGRIND:
		timeout *= 4
	end = time.monotonic() + timeout
	last = None
	while time.monotonic() < end:
		last = predicate()
		if last:
			return last
		time.sleep(interval)
	raise Failure(message + (f" (último valor: {last!r})" if last not in (None, False) else ""))


def slow(seconds):
	"""Tiempo a esperar, más largo con valgrind."""
	return seconds * (4 if VALGRIND else 1)


# ─── Registro de pruebas ───────────────────────────────────────────────────────

TESTS = []


def test(suite):
	def register(function):
		TESTS.append((suite, function.__name__, function))
		return function
	return register


# ─── Valgrind ──────────────────────────────────────────────────────────────────

def valgrind_prefix(log_pattern):
	return [
		"valgrind", "--quiet", "--leak-check=full", "--show-leak-kinds=definite,indirect",
		"--errors-for-leak-kinds=definite,indirect", "--track-fds=no", "--child-silent-after-fork=yes",
		f"--log-file={log_pattern}",
	]


def valgrind_problems(pattern):
	"""Errores o fugas en los logs de valgrind que encajan con pattern."""
	problems = []
	for path in sorted(glob.glob(pattern)):
		with open(path, errors="replace") as file:
			text = file.read()
		if re.search(r"ERROR SUMMARY: [1-9]", text) or re.search(r"(definitely|indirectly) lost: [1-9]", text) or "Invalid " in text:
			problems.append(f"{os.path.basename(path)}:\n{text[-3000:]}")
	return problems


# ─── HTTP por socket UNIX ──────────────────────────────────────────────────────

class UnixHTTPConnection(http.client.HTTPConnection):
	def __init__(self, path, timeout=10):
		super().__init__("localhost", timeout=timeout)
		self.unix_path = path

	def connect(self):
		self.sock = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
		self.sock.settimeout(self.timeout)
		self.sock.connect(self.unix_path)


def free_port():
	with socket.socket() as sock:
		sock.bind(("127.0.0.1", 0))
		return sock.getsockname()[1]


# ─── Daemon ────────────────────────────────────────────────────────────────────

class Daemon:
	"""Un taskmasterd con su configuración en un directorio temporal.

	programs: texto de configuración con las secciones [program:x] y [group:x]
	inet: añade [inet_http_server] en un puerto libre; auth: (usuario, contraseña) en los dos servidores
	"""

	def __init__(self, programs="", inet=False, auth=None, taskmasterd="", foreground=True, start=True, config_password=None, limits=""):
		self.dir = tempfile.mkdtemp(prefix="tm-test-")
		self.conf = os.path.join(self.dir, "taskmasterd.conf")
		self.sock = os.path.join(self.dir, "tm.sock")
		self.log = os.path.join(self.dir, "taskmasterd.log")
		self.pidfile = os.path.join(self.dir, "taskmasterd.pid")
		self.port = free_port() if inet else None
		self.auth = auth
		self.config_password = config_password
		self.limits = limits					# Órdenes de ulimit antes de arrancar (p. ej. "-Sn 256")
		self.foreground = foreground
		self.process = None
		self.ctl_count = 0
		self.ptys = []
		self.write_config(programs, taskmasterd)
		if start:
			self.start()

	# Configuración

	def write_config(self, programs, taskmasterd=""):
		auth = f"username={self.auth[0]}\npassword={self.config_password or self.auth[1]}\n" if self.auth else ""
		text = textwrap.dedent(f"""\
			[taskmasterd]
			nodaemon={'true' if self.foreground else 'false'}
			logfile={self.log}
			pidfile={self.pidfile}
			childlogdir={self.dir}
			directory={self.dir}
			loglevel=debug
			{taskmasterd}

			[unix_http_server]
			file={self.sock}
			""") + auth
		if self.port:
			text += f"\n[inet_http_server]\nport=127.0.0.1:{self.port}\n" + auth
		text += "\n" + textwrap.dedent(programs)
		with open(self.conf, "w") as file:
			file.write(text)
		self.programs = programs

	def path(self, name):
		return os.path.join(self.dir, name)

	def read(self, name):
		try:
			with open(self.path(name), errors="replace") as file:
				return file.read()
		except FileNotFoundError:
			return ""

	def daemon_log(self):
		return self.read("taskmasterd.log")

	# Ciclo de vida

	def start(self):
		command = [DAEMON_BIN, "-c", self.conf]
		if VALGRIND:
			command = valgrind_prefix(self.path("vg-daemon.%p.log")) + command
		if self.limits:
			command = ["bash", "-c", f"ulimit {self.limits} && exec \"$@\"", "bash"] + command
		self.output = open(self.path("daemon.out"), "w")
		self.process = subprocess.Popen(command, stdout=self.output, stderr=subprocess.STDOUT, stdin=subprocess.DEVNULL, cwd=self.dir, start_new_session=True)
		if self.foreground:
			wait_until(lambda: self.process.poll() is not None or self.ping(), timeout=10, message="taskmasterd no ha arrancado")
			check(self.process.poll() is None, "taskmasterd terminó al arrancar:\n" + self.read("daemon.out"))
		else:
			self.process.wait(timeout=slow(10))
			wait_until(self.ping, timeout=10, message="taskmasterd no ha arrancado en segundo plano")

	def ping(self):
		try:
			status, _ = self.api("GET", "/api/pid", timeout=1)
			return status == 200
		except OSError:
			return False

	def daemon_pid(self):
		return self.api("GET", "/api/pid")[1]["pid"]

	def stop(self):
		"""Para el daemon (shutdown) y comprueba que termina. Devuelve los problemas de valgrind."""
		problems = []
		if self.ping():
			try:
				self.api("POST", "/api/shutdown")
			except OSError:
				pass
		if self.foreground and self.process:
			try:
				self.process.wait(timeout=slow(30))
			except subprocess.TimeoutExpired:
				self.process.kill()
				self.process.wait()
				problems.append("taskmasterd no terminó tras shutdown")
		else:
			try:
				wait_until(lambda: not self.ping() and not os.path.exists(self.pidfile), timeout=30)
			except Failure:
				problems.append("taskmasterd no terminó tras shutdown")
		if self.process and self.process.stdout:
			pass
		if hasattr(self, "output"):
			self.output.close()
		if VALGRIND:
			time.sleep(0.5)
			problems += valgrind_problems(self.path("vg-*.log"))
		return problems

	def kill(self):
		if self.process and self.process.poll() is None:
			try:
				os.killpg(self.process.pid, signal.SIGKILL)
			except OSError:
				pass
			self.process.wait()
		if self.foreground is False and os.path.exists(self.pidfile):
			try:
				os.kill(int(open(self.pidfile).read().strip()), signal.SIGKILL)
			except (OSError, ValueError):
				pass

	# API

	def api(self, method, path, body=None, headers=None, timeout=10):
		connection = UnixHTTPConnection(self.sock, timeout=slow(timeout))
		headers = dict(headers or {})
		if self.auth and "Authorization" not in headers:
			headers["Authorization"] = "Basic " + base64.b64encode(f"{self.auth[0]}:{self.auth[1]}".encode()).decode()
		data = None
		if body is not None:
			data = json.dumps(body)
			headers["Content-Type"] = "application/json"
		try:
			connection.request(method, path, body=data, headers=headers)
			response = connection.getresponse()
			raw = response.read().decode(errors="replace")
		finally:
			connection.close()
		try:
			return response.status, json.loads(raw)
		except ValueError:
			return response.status, raw

	def processes(self):
		status, body = self.api("GET", "/api/status")
		check(status == 200, f"/api/status devolvió {status}")
		return {p["program"] + ":" + p["name"]: p for p in body["processes"]}

	def proc(self, target):
		processes = self.processes()
		check(target in processes, f"{target} no está en status: {sorted(processes)}")
		return processes[target]

	def state(self, target):
		return self.proc(target)["state"]

	def wait_state(self, target, *states, timeout=10):
		return wait_until(lambda: self.state(target) in states and self.proc(target), timeout=timeout,
			message=f"{target} no llegó a {'/'.join(states)} (está en {self.state(target)})")

	def command(self, action, *targets, wait=True):
		status, body = self.api("POST", "/api/" + action, {"targets": list(targets), "wait": wait}, timeout=60)
		check(status == 200, f"{action} devolvió {status}: {body}")
		return body["results"]

	# taskmasterctl

	def ctl(self, *args, stdin=None, env=None, timeout=30, config=True):
		"""Ejecuta taskmasterctl. Devuelve (código de salida, salida sin colores)."""
		self.ctl_count += 1
		command = [CTL_BIN] + (["-c", self.conf] if config else []) + list(args)
		if VALGRIND:
			command = valgrind_prefix(self.path(f"vg-ctl-{self.ctl_count}.%p.log")) + command
		result = subprocess.run(command, input=stdin, capture_output=True, text=True, timeout=slow(timeout),
			env=env or dict(os.environ, HOME=self.dir), cwd=self.dir)
		return result.returncode, strip_ansi(result.stdout + result.stderr)

	def pty(self, *args, **kwargs):
		self.ctl_count += 1
		command = [CTL_BIN, "-c", self.conf] + list(args)
		if VALGRIND:
			command = valgrind_prefix(self.path(f"vg-ctl-{self.ctl_count}.%p.log")) + command
		term = Pty(command, cwd=self.dir, env=dict(os.environ, HOME=self.dir, TERM="xterm-256color"), **kwargs)
		self.ptys.append(term)
		return term

	def cleanup(self):
		for term in self.ptys:
			term.close()
		self.kill()
		if not KEEP:
			subprocess.run(["rm", "-rf", self.dir])


# ─── Pseudo-terminal ───────────────────────────────────────────────────────────

class Pty:
	"""Un programa en un pseudo-terminal. expect() busca en la salida sin secuencias de escape."""

	def __init__(self, command, cwd=None, env=None, rows=30, cols=120):
		self.pid, self.fd = pty.fork()
		if self.pid == 0:
			try:
				os.chdir(cwd or ".")
				os.execvpe(command[0], command, env or os.environ)
			finally:
				os._exit(127)
		fcntl.ioctl(self.fd, termios.TIOCSWINSZ, struct.pack("HHHH", rows, cols, 0, 0))
		self.raw = b""
		self.consumed = 0
		self.status = None

	def read_available(self, timeout=0.05):
		while True:
			ready, _, _ = select.select([self.fd], [], [], timeout)
			if not ready:
				return
			try:
				data = os.read(self.fd, 65536)
			except OSError as error:
				if error.errno == errno.EIO:
					return
				raise
			if not data:
				return
			self.raw += data
			timeout = 0.02

	@property
	def text(self):
		return strip_ansi(self.raw.decode(errors="replace")).replace("\r", "")

	def send(self, data):
		if isinstance(data, str):
			data = data.encode()
		os.write(self.fd, data)

	def sendline(self, line):
		self.send(line + "\r")

	def expect(self, pattern, timeout=5):
		"""Espera a que pattern (texto o regex compilada) aparezca después de lo ya consumido."""
		def found():
			self.read_available()
			text = self.text
			if isinstance(pattern, str):
				index = text.find(pattern, self.consumed)
				if index >= 0:
					self.consumed = index + len(pattern)
					return True
			else:
				match = pattern.search(text, self.consumed)
				if match:
					self.consumed = match.end()
					return True
			return False
		try:
			wait_until(found, timeout=timeout, interval=0.05)
		except Failure:
			raise Failure(f"no aparece {pattern!r} en el terminal. Últimos datos:\n{self.text[self.consumed:][-1500:]}")

	def settle(self, seconds=0.3):
		time.sleep(slow(seconds))
		self.read_available()
		self.consumed = len(self.text)

	def wait_exit(self, timeout=10):
		def exited():
			self.read_available()
			pid, status = os.waitpid(self.pid, os.WNOHANG)
			if pid:
				self.status = os.waitstatus_to_exitcode(status)
				return True
			return False
		wait_until(exited, timeout=timeout, message="taskmasterctl no ha terminado")
		return self.status

	def close(self):
		if self.status is None:
			try:
				os.kill(self.pid, signal.SIGKILL)
				os.waitpid(self.pid, 0)
			except OSError:
				pass
		# Solo una vez: con varias pruebas a la vez, otro hilo puede haber reutilizado ya ese número
		if self.fd != -1:
			os.close(self.fd)
			self.fd = -1


# ─── WebSocket mínimo (cliente) ────────────────────────────────────────────────

class WebSocket:
	def __init__(self, sock_path=None, port=None, path="/", headers=None):
		if sock_path:
			self.sock = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
			self.sock.connect(sock_path)
			host = "localhost"
		else:
			self.sock = socket.create_connection(("127.0.0.1", port))
			host = f"127.0.0.1:{port}"
		self.sock.settimeout(slow(5))
		key = base64.b64encode(os.urandom(16)).decode()
		request = f"GET {path} HTTP/1.1\r\nHost: {host}\r\nUpgrade: websocket\r\nConnection: Upgrade\r\nSec-WebSocket-Key: {key}\r\nSec-WebSocket-Version: 13\r\n"
		for name, value in (headers or {}).items():
			request += f"{name}: {value}\r\n"
		self.sock.sendall((request + "\r\n").encode())
		self.buffer = b""
		while b"\r\n\r\n" not in self.buffer:
			chunk = self.sock.recv(65536)
			if not chunk:
				break
			self.buffer += chunk
		head, _, self.buffer = self.buffer.partition(b"\r\n\r\n")
		self.status = int(head.split(b" ")[1]) if head else 0

	def send(self, opcode, data):
		if isinstance(data, str):
			data = data.encode()
		mask = os.urandom(4)
		length = len(data)
		header = bytes([0x80 | opcode])
		if length < 126:
			header += bytes([0x80 | length])
		elif length < 65536:
			header += bytes([0x80 | 126]) + struct.pack("!H", length)
		else:
			header += bytes([0x80 | 127]) + struct.pack("!Q", length)
		self.sock.sendall(header + mask + bytes(b ^ mask[i % 4] for i, b in enumerate(data)))

	def frames(self, seconds=1.0):
		"""Lee frames durante unos segundos. Devuelve [(opcode, datos)]."""
		end = time.monotonic() + slow(seconds)
		result = []
		while time.monotonic() < end:
			self.sock.settimeout(max(0.05, end - time.monotonic()))
			try:
				chunk = self.sock.recv(65536)
				if not chunk:
					break
				self.buffer += chunk
			except socket.timeout:
				pass
			while len(self.buffer) >= 2:
				opcode, length, offset = self.buffer[0] & 0x0F, self.buffer[1] & 0x7F, 2
				if length == 126:
					if len(self.buffer) < 4:
						break
					length, offset = struct.unpack("!H", self.buffer[2:4])[0], 4
				elif length == 127:
					if len(self.buffer) < 10:
						break
					length, offset = struct.unpack("!Q", self.buffer[2:10])[0], 10
				if len(self.buffer) < offset + length:
					break
				result.append((opcode, self.buffer[offset:offset + length]))
				self.buffer = self.buffer[offset + length:]
		return result

	def close(self):
		try:
			self.send(8, b"")
		except OSError:
			pass
		self.sock.close()


# ─── Ejecución ─────────────────────────────────────────────────────────────────

class Context:
	"""Lo que recibe cada prueba: crea daemons y los limpia al terminar."""

	def __init__(self):
		self.daemons = []
		self.problems = []

	def daemon(self, programs="", start=True, **kwargs):
		daemon = Daemon(programs, start=False, **kwargs)
		self.daemons.append(daemon)
		if start:
			daemon.start()
		return daemon

	def finish(self):
		for daemon in self.daemons:
			try:
				self.problems += daemon.stop()
			except Exception as error:
				self.problems.append(f"al parar el daemon: {error}")
			daemon.cleanup()


def run_test(function):
	"""Ejecuta una prueba. Devuelve (ok, mensaje, segundos)."""
	context = Context()
	start = time.monotonic()
	message = ""
	ok = True
	try:
		function(context)
	except Failure as error:
		ok, message = False, str(error)
	except Exception:
		ok, message = False, traceback.format_exc()
	finally:
		if not ok and KEEP:
			message += "\n  directorios: " + " ".join(d.dir for d in context.daemons)
		context.finish()
	if context.problems:
		ok = False
		message += ("\n" if message else "") + "\n".join(context.problems)
	return ok, message, time.monotonic() - start
