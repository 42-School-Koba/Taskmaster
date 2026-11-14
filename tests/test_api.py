"""El servidor HTTP: autenticación, API, web, tail en vivo y attach por WebSocket."""

import base64
import http.client
import json
import socket
import time

from harness import test, check, wait_until, slow, WebSocket


def inet(d, method, path, body=None, headers=None):
	connection = http.client.HTTPConnection("127.0.0.1", d.port, timeout=slow(10))
	headers = dict(headers or {})
	data = None
	if body is not None:
		data = json.dumps(body) if not isinstance(body, str) else body
		headers.setdefault("Content-Type", "application/json")
	connection.request(method, path, body=data, headers=headers)
	response = connection.getresponse()
	raw = response.read().decode(errors="replace")
	result = (response.status, dict((k.lower(), v) for k, v in response.getheaders()), raw)
	connection.close()
	return result


def basic(user, password):
	return {"Authorization": "Basic " + base64.b64encode(f"{user}:{password}".encode()).decode()}


@test("api")
def authentication(t):
	d = t.daemon("[program:x]\ncommand=sleep 100\n", inet=True, auth=("admin", "secret"))
	status, _, _ = inet(d, "GET", "/api/status")
	check(status == 401, f"sin credenciales debería dar 401, dio {status}")
	status, _, _ = inet(d, "GET", "/api/status", headers=basic("admin", "wrong"))
	check(status == 401, f"con contraseña incorrecta debería dar 401, dio {status}")
	status, _, body = inet(d, "GET", "/api/status", headers=basic("admin", "secret"))
	check(status == 200 and "processes" in body, f"con credenciales debería dar 200, dio {status}")


@test("api")
def too_many_failed_logins(t):
	d = t.daemon("", inet=True, auth=("admin", "secret"))
	statuses = [inet(d, "GET", "/api/status", headers=basic("admin", "bad"))[0] for _ in range(6)]
	check(statuses[-1] == 429, f"tras 5 fallos debería bloquear con 429: {statuses}")
	status, _, _ = inet(d, "GET", "/api/status", headers=basic("admin", "secret"))
	check(status == 429, "durante el bloqueo ni las credenciales buenas deberían entrar")


@test("api")
def sha_password(t):
	# SHA-1 de "secret"
	d = t.daemon("", inet=True, auth=("admin", "secret"), config_password="{SHA}e5e9fa1ba31ecd1ae84f75caaa474f3a663f05f4")
	status, _, _ = inet(d, "GET", "/api/status", headers=basic("admin", "secret"))
	check(status == 200, f"la contraseña en {{SHA}} debería aceptar 'secret', dio {status}")


@test("api")
def web_page_and_session(t):
	d = t.daemon("[program:x]\ncommand=sleep 100\n", inet=True, auth=("admin", "secret"))
	status, headers, page = inet(d, "GET", "/")
	check(status == 200 and "<title>Taskmaster</title>" in page, f"la página no se sirve: {status}")
	check("content-security-policy" in headers and headers.get("x-frame-options") == "DENY", "faltan las cabeceras de seguridad")
	check("xterm" in page, "la página debería cargar xterm.js")

	status, headers, _ = inet(d, "POST", "/api/login", {"username": "admin", "password": "wrong"})
	check(status == 401, f"login incorrecto debería dar 401, dio {status}")
	status, headers, _ = inet(d, "POST", "/api/login", {"username": "admin", "password": "secret"})
	check(status == 200 and "tm_session=" in headers.get("set-cookie", ""), "el login debería poner la cookie de sesión")
	cookie = headers["set-cookie"].split(";")[0]
	check("HttpOnly" in headers["set-cookie"] and "SameSite=Strict" in headers["set-cookie"], "la cookie debería ser HttpOnly y SameSite=Strict")

	status, _, _ = inet(d, "GET", "/api/status", headers={"Cookie": cookie})
	check(status == 200, f"con la cookie debería dar 200, dio {status}")
	inet(d, "POST", "/api/logout", headers={"Cookie": cookie})
	status, _, _ = inet(d, "GET", "/api/status", headers={"Cookie": cookie})
	check(status == 401, f"tras logout la cookie no debería valer, dio {status}")


@test("api")
def post_requires_json(t):
	d = t.daemon("[program:x]\ncommand=sleep 100\n", inet=True)
	status, _, _ = inet(d, "POST", "/api/stop", body="targets=x", headers={"Content-Type": "application/x-www-form-urlencoded"})
	check(status == 400, f"un POST que no es JSON debería dar 400 (CSRF), dio {status}")


@test("api")
def errors_and_not_found(t):
	d = t.daemon("[program:x]\ncommand=sleep 100\n")
	status, _ = d.api("GET", "/api/nope")
	check(status == 404, f"ruta desconocida: {status}")
	status, _ = d.api("GET", "/api/start")
	check(status == 405, f"método incorrecto: {status}")
	status, body = d.api("POST", "/api/start", {"targets": ["ghost"]})
	check(status == 200 and body["results"][0]["ok"] is False and "no such process" in body["results"][0]["message"], f"proceso desconocido: {body}")
	status, _ = d.api("POST", "/api/signal", {"targets": ["x"], "signal": "NOPE"})
	check(status == 400, f"señal inválida: {status}")


@test("api")
def start_waits_until_running(t):
	d = t.daemon("[program:slow]\ncommand=sleep 100\nautostart=false\nstartsecs=2\n")
	start = time.monotonic()
	results = d.command("start", "slow")
	elapsed = time.monotonic() - start
	check(results[0]["ok"] and results[0]["message"] == "started", f"start: {results}")
	check(elapsed >= 1.9, f"debería esperar a startsecs=2, tardó {elapsed:.1f}")
	check(d.state("slow:slow_00") == "RUNNING", "debería estar en RUNNING al responder")


@test("api")
def start_reports_fatal(t):
	d = t.daemon("[program:bad]\ncommand=false\nautostart=false\nstartsecs=1\nstartretries=1\n")
	results = d.command("start", "bad")
	check(not results[0]["ok"], f"start de un proceso que no arranca debería fallar: {results}")


@test("api")
def tail_follow(t):
	d = t.daemon("[program:clock]\ncommand=bash -c 'while true; do echo tick-$SECONDS; sleep 0.3; done'\n")
	d.wait_state("clock:clock_00", "RUNNING")
	sock = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
	sock.connect(d.sock)
	sock.sendall(b"GET /api/tail?name=clock&follow=1 HTTP/1.1\r\nHost: x\r\n\r\n")
	sock.settimeout(slow(3))
	data = b""
	end = time.monotonic() + slow(2)
	while time.monotonic() < end:
		try:
			data += sock.recv(65536)
		except socket.timeout:
			break
	sock.close()
	check(b"Transfer-Encoding: chunked" in data, "tail -f debería responder por trozos")
	check(data.count(b"tick-") >= 4, f"deberían llegar líneas nuevas mientras sigue abierto: {data[-300:]!r}")


@test("api")
def attach_websocket(t):
	d = t.daemon("[program:sh]\ncommand=bash --norc -i\ntty_mode=true\nstopsignal=HUP\n", inet=True)
	d.wait_state("sh:sh_00", "RUNNING")
	ws = WebSocket(port=d.port, path="/api/attach?name=sh", headers={"Origin": "http://evil.example"})
	check(ws.status == 403, f"un Origin de otra web debería dar 403, dio {ws.status}")
	ws.close()

	ws = WebSocket(port=d.port, path="/api/attach?name=sh", headers={"Origin": f"http://127.0.0.1:{d.port}"})
	check(ws.status == 101, f"attach debería cambiar a WebSocket, dio {ws.status}")
	ws.send(1, json.dumps({"type": "resize", "rows": 33, "cols": 99}))
	ws.send(2, "stty size; echo done-$((6*7))\r")
	output = b"".join(data for opcode, data in ws.frames(1.5) if opcode == 2)
	check(b"done-42" in output, f"la orden no volvió por el terminal: {output[-300:]!r}")
	check(b"33 99" in output, "el tamaño de la ventana no llegó al terminal")
	ws.close()
	check(d.state("sh:sh_00") == "RUNNING", "soltar el attach no debería parar el proceso")
