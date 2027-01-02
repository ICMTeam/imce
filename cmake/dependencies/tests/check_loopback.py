# SPDX-License-Identifier: Apache-2.0
"""Check of the loopback source itself (loopback_source.py), run by ctest
when the tests take their archives from it:

    python3 -I check_loopback.py <loopback_source.py> <manifest> <archive directory> <work>

Each case starts its own source in <work>/<case> with a small client as the
command and compares the source's exit status and log with the expected:

  staged       the client fetches every staged file with the run's
               authority: the bytes equal the archive (the truncated copy
               lacks exactly its last byte); exit 0, the server stopped
  verify       the client fetches a staged file without the authority: the
               TLS handshake is refused; exit 0
  not_staged   the client asks for a file that is not staged: 404, and the
               source exits 1 naming the request although the client passed
  other_method the client sends POST for a staged file and a request with a
               method HTTP does not define: each answered with an error, and
               the source exits 1 naming both although the client passed
  status       the client exits 3: the source exits 3 and stops the server;
               afterwards nothing accepts connections on its port
"""

from __future__ import annotations

import json
import shutil
import socket
import subprocess
import sys
from pathlib import Path

CLIENT = r"""
import json, os, ssl, sys, urllib.error, urllib.request
case, source = sys.argv[1], sys.argv[2]
manifest = json.load(open(os.environ["IMCE_LOOPBACK_MANIFEST"]))
truncated = json.load(open(os.environ["IMCE_LOOPBACK_TRUNCATED"]))
ca = ssl.create_default_context(cafile=os.environ["IMCE_LOOPBACK_CA"])
def get(url, context):
    with urllib.request.urlopen(url, context=context, timeout=30) as r:
        return r.read()
first = manifest["engine"][0]
if case == "staged":
    for e in manifest["engine"]:
        name = e["url"].rsplit("/", 1)[-1]
        want = open(os.path.join(source, f"{e['name']}-{e['version']}-{name}"), "rb").read()
        assert get(e["url"], ca) == want, e["url"]
    name = first["url"].rsplit("/", 1)[-1]
    want = open(os.path.join(source, f"{first['name']}-{first['version']}-{name}"), "rb").read()
    got = get(truncated["engine"][0]["url"], ca)
    assert got == want[:-1] and len(got) == len(want) - 1
    print("client: staged files served byte for byte")
elif case == "verify":
    try:
        get(first["url"], ssl.create_default_context())
    except urllib.error.URLError as error:
        assert isinstance(error.reason, ssl.SSLCertVerificationError), error
        print("client: refused without the authority")
    else:
        sys.exit("client: fetched without the authority")
elif case == "not_staged":
    base = first["url"].rsplit("/", 1)[0]
    try:
        get(base + "/other.tar.gz", ca)
    except urllib.error.HTTPError as error:
        assert error.code == 404, error.code
        print("client: 404 for a file not staged")
    else:
        sys.exit("client: a file not staged was served")
elif case == "other_method":
    import http.client
    host, port = first["url"].split("/")[2].split(":")
    name = first["url"].rsplit("/", 1)[-1]
    for method in ("POST", "BREW"):
        conn = http.client.HTTPSConnection(host, int(port), context=ca, timeout=30)
        conn.request(method, "/" + name)
        status = conn.getresponse().status
        conn.close()
        assert status == 501, (method, status)
    print("client: 501 for POST and BREW")
elif case == "status":
    sys.exit(3)
"""


def closed(copy: Path) -> bool:
    """Whether nothing accepts connections on the port of the manifest copy."""
    port = int(json.loads(copy.read_text())["engine"][0]["url"].split("/")[2].split(":")[1])
    try:
        socket.create_connection(("127.0.0.1", port), timeout=5).close()
    except OSError:
        return True
    return False


def main(argv: list[str]) -> int:
    if len(argv) != 4:
        print(__doc__, file=sys.stderr)
        return 2
    tool, manifest, source, work = argv
    Path(work).mkdir(parents=True, exist_ok=True)
    client = Path(work) / "client.py"
    client.write_text(CLIENT)
    failures = 0
    cases = (("staged", 0, ["client: staged files served byte for byte",
                            "loopback source: stopped"]),
             ("verify", 0, ["client: refused without the authority"]),
             ("not_staged", 1, ["client: 404 for a file not staged",
                                "loopback source: FAIL requests answered with an error: "
                                "404 GET /other.tar.gz HTTP/1.1"]),
             ("other_method", 1, ["client: 501 for POST and BREW",
                                  "loopback source: FAIL requests answered with an error: "
                                  "501 POST /googletest-1.18.0.tar.gz HTTP/1.1, "
                                  "501 BREW /googletest-1.18.0.tar.gz HTTP/1.1"]),
             ("status", 3, ["loopback source: stopped"]))
    for case, status, lines in cases:
        shutil.rmtree(Path(work) / case, ignore_errors=True)  # a rerun starts afresh
        done = subprocess.run(
            [sys.executable, "-I", tool, "--manifest", manifest, "--source", source,
             "--work", str(Path(work) / case), "--",
             sys.executable, "-I", str(client), case, source],
            capture_output=True, text=True, timeout=120)
        text = done.stdout + done.stderr
        missing = [line for line in lines if line not in text.split("\n")]
        if done.returncode != status or missing:
            print(f"FAIL {case}: exit {done.returncode} (expected {status}), missing {missing}\n"
                  + text)
            failures += 1
        elif case == "status" and not closed(Path(work) / case / "dependencies.json"):
            print("FAIL status: the port still accepts connections after the source exited")
            failures += 1
        else:
            print(f"PASS {case}: exit {status}, " + "; ".join(lines))
    if json.loads(Path(manifest).read_text())["engine"] == []:
        print("FAIL the manifest has no engine entries")
        failures += 1
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
