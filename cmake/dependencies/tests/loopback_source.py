# SPDX-License-Identifier: Apache-2.0
"""A loopback HTTPS source for the pinned archives, for the CTX-DEPS tests
on a host without Internet access (lead decision of 2027-01-03). Test
harness only: cmake/dependencies/ImceDependencies.cmake is unchanged and
still downloads over https with TLS verification and checks each archive
against its pin.

    python3 -I loopback_source.py --manifest docs/dependencies.json \
        --source <directory with the pinned archives> --work <new directory> \
        -- <command> [<argument>...]

The harness
- makes a certificate authority and a server certificate for 127.0.0.1 in
  <work> with openssl (made for this run, never committed);
- stages, for each entry of the manifest, the archive
  <name>-<version>-<file> of <source> as /<file>, and a copy of the first
  one without its last byte as /truncated/<file>: nothing else is served;
- serves them over HTTPS on 127.0.0.1 at a port the system chooses and logs
  each request line;
- writes <work>/dependencies.json, the manifest with each url replaced by the
  loopback one and every other field (the pinned SHA-256 included) as in
  the manifest, and <work>/truncated.json, the same with the first url
  pointing at the truncated copy;
- runs the command with IMCE_LOOPBACK_MANIFEST, IMCE_LOOPBACK_TRUNCATED and
  IMCE_LOOPBACK_CA naming those files and the authority, and with 127.0.0.1
  exempt from any proxy;
- stops the server however the command ends, and exits with the command's
  status, or 1 when any request was answered with an error even if the
  command passed: a GET for a file not staged (404), any other method (501)
  or a malformed request (400).
"""

from __future__ import annotations

import http.server
import json
import os
import shutil
import signal
import subprocess
import sys
import threading
from pathlib import Path


def fail(text: str) -> None:
    print(f"loopback source: {text}", file=sys.stderr, flush=True)
    sys.exit(2)


def certificates(work: Path) -> tuple[Path, Path, Path]:
    def run(*args: str) -> None:
        done = subprocess.run(["openssl", *args], cwd=work, capture_output=True, text=True)
        if done.returncode != 0:
            fail(f"openssl {args[0]} failed: {done.stderr.strip()[:400]}")
    run("req", "-x509", "-newkey", "rsa:2048", "-nodes", "-days", "1",
        "-subj", "/CN=IMCE loopback test authority", "-keyout", "ca.key", "-out", "ca.pem",
        "-addext", "basicConstraints=critical,CA:TRUE",
        "-addext", "keyUsage=critical,keyCertSign")
    run("req", "-newkey", "rsa:2048", "-nodes", "-subj", "/CN=127.0.0.1",
        "-keyout", "server.key", "-out", "server.csr")
    (work / "server.ext").write_text("subjectAltName=IP:127.0.0.1\nbasicConstraints=CA:FALSE\n"
                                     "extendedKeyUsage=serverAuth\n")
    run("x509", "-req", "-in", "server.csr", "-CA", "ca.pem", "-CAkey", "ca.key",
        "-CAcreateserial", "-days", "1", "-extfile", "server.ext", "-out", "server.pem")
    return work / "ca.pem", work / "server.pem", work / "server.key"


def main(argv: list[str]) -> int:
    if "--" not in argv:
        fail("usage: --manifest M --source S --work W -- COMMAND...")
    split = argv.index("--")
    opts, command = argv[:split], argv[split + 1:]
    if len(opts) != 6 or opts[0::2] != ["--manifest", "--source", "--work"] or not command:
        fail("usage: --manifest M --source S --work W -- COMMAND...")
    manifest, source, work = Path(opts[1]), Path(opts[3]), Path(opts[5]).resolve()
    if work.exists():
        fail(f"{work} exists; give a new directory")
    work.mkdir(parents=True)
    root = work / "www"
    (root / "truncated").mkdir(parents=True)

    data = json.loads(manifest.read_text(encoding="utf-8"))
    entries = data["engine"]
    served: dict[str, Path] = {}
    for n, entry in enumerate(entries):
        name = entry["url"].rstrip("/").rsplit("/", 1)[-1]
        archive = source / f"{entry['name']}-{entry['version']}-{name}"
        if not archive.is_file():
            fail(f"{archive.name} is not in {source}")
        if f"/{name}" in served:
            fail(f"two entries share the file name {name}")
        shutil.copyfile(archive, root / name)
        served[f"/{name}"] = root / name
        if n == 0:
            first = name
            blob = archive.read_bytes()
            (root / "truncated" / name).write_bytes(blob[:-1])
            served[f"/truncated/{name}"] = root / "truncated" / name

    ca, cert, key = certificates(work)
    unexpected: list[str] = []

    class Handler(http.server.BaseHTTPRequestHandler):
        def log_message(self, fmt: str, *args: object) -> None:
            print("loopback source: request " + (fmt % args), file=sys.stderr, flush=True)

        def send_error(self, code: int, message: str | None = None,
                       explain: str | None = None) -> None:
            # Every error answer fails the run: a file not staged (404), any
            # method but GET (501), a malformed request (400).
            unexpected.append(f"{code} {self.requestline or '<no request line>'}")
            super().send_error(code, message, explain)

        def do_GET(self) -> None:
            path = served.get(self.path)
            if path is None:
                self.send_error(404)
                return
            body = path.read_bytes()
            self.send_response(200)
            self.send_header("Content-Type", "application/octet-stream")
            self.send_header("Content-Length", str(len(body)))
            self.end_headers()
            self.wfile.write(body)

    import ssl
    class Server(http.server.ThreadingHTTPServer):
        def handle_error(self, request: object, client_address: tuple) -> None:
            # A client that drops the connection (a refused certificate in
            # the no_ca case) is logged in one line, not as a traceback.
            print(f"loopback source: connection ended: {sys.exc_info()[1]!r}",
                  file=sys.stderr, flush=True)

    server = Server(("127.0.0.1", 0), Handler)
    context = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
    context.load_cert_chain(cert, key)
    server.socket = context.wrap_socket(server.socket, server_side=True)
    port = server.server_address[1]
    base = f"https://127.0.0.1:{port}"

    def copy(first_url: str) -> dict:
        out = json.loads(json.dumps(data))
        for n, entry in enumerate(out["engine"]):
            name = entry["url"].rstrip("/").rsplit("/", 1)[-1]
            entry["url"] = f"{base}/{name}"
        out["engine"][0]["url"] = first_url
        return out
    (work / "dependencies.json").write_text(json.dumps(copy(f"{base}/{first}"), indent=2) + "\n")
    (work / "truncated.json").write_text(
        json.dumps(copy(f"{base}/truncated/{first}"), indent=2) + "\n")

    thread = threading.Thread(target=server.serve_forever, daemon=True)
    thread.start()
    print(f"loopback source: serving {', '.join(sorted(served))} at {base} "
          f"(authority {ca.name} made for this run)", file=sys.stderr, flush=True)
    env = dict(os.environ)
    env.update(IMCE_LOOPBACK_MANIFEST=str(work / "dependencies.json"),
               IMCE_LOOPBACK_TRUNCATED=str(work / "truncated.json"),
               IMCE_LOOPBACK_CA=str(ca))
    for var in ("no_proxy", "NO_PROXY"):
        env[var] = ",".join(filter(None, [env.get(var, ""), "127.0.0.1"]))
    child = None

    def stop(signum: int, _frame: object) -> None:
        if child is not None and child.poll() is None:
            child.send_signal(signum)
    signal.signal(signal.SIGTERM, stop)
    signal.signal(signal.SIGINT, stop)
    try:
        child = subprocess.Popen(command, env=env)
        status = child.wait()
    finally:
        server.shutdown()
        server.server_close()
        print("loopback source: stopped", file=sys.stderr, flush=True)
    if unexpected:
        print("loopback source: FAIL requests answered with an error: " + ", ".join(unexpected),
              file=sys.stderr, flush=True)
        return 1
    if status < 0:
        return 128 - status
    return status


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
