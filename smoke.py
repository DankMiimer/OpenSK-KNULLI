"""Run only the named ARM binaries over SSH in an idle KNULLI session."""
import argparse
import hashlib
import io
import pathlib
import re
import subprocess
import tarfile

parser = argparse.ArgumentParser()
parser.add_argument("host", help="user@hostname with key auth and known host key")
parser.add_argument("build", type=pathlib.Path)
parser.add_argument("--core-only", action="store_true")
args = parser.parse_args()
if not re.fullmatch(r"[\w.]+@[\w.-]+", args.host):
    parser.error("expected user@host")
ssh = ["ssh", "-oBatchMode=yes", "-oConnectTimeout=6", "-oStrictHostKeyChecking=yes", args.host]


def remote(command, data=b"", timeout=15):
    proc = subprocess.run(ssh + [command], input=data, stdout=subprocess.PIPE,
                          stderr=subprocess.STDOUT, timeout=timeout)
    result = proc.stdout.decode(errors="replace")
    print(result, end="", flush=True)
    proc.check_returncode()
    return result.strip()


check = """
set -eu
test "$(uname -m)" = aarch64
test "$(stat -f -c %T /tmp)" = tmpfs
curl -fsS -m 3 http://127.0.0.1:1234/isIdle | grep -w true
"""
remote(check + "uname -mrs; df -h /tmp; ps -o pid,comm | grep emulationstatio")
bins = ["tests/test_app_world", "tests/test_app_quality"]
if not args.core_only:
    bins += ["make-scene"]
archive = io.BytesIO()
with tarfile.open(fileobj=archive, mode="w:gz") as tar:
    for binary in bins:
        path = args.build / binary
        blob = path.read_bytes()
        if blob[:4] != b"\x7fELF" or blob[18:20] != b"\xb7\x00" or len(blob) > 32000000:
            raise ValueError(f"Expected small AArch64 ELF for {binary}")
        digest = hashlib.sha256(blob).hexdigest()
        print(digest, path.name)
        tar.add(path, arcname=path.name, recursive=False)
        check += f"echo '{digest}  {path.name}' | sha256sum -c -\nchmod 700 {path.name}\n"

folder = remote("umask 077; mktemp -d /tmp/osk-check.XXXXXXXX")
if not re.fullmatch(r"/tmp/osk-check\.[a-zA-Z0-9]{8}", folder):
    raise RuntimeError("Unexpected temporary path")
try:
    script = f"set -eu; cd {folder}; umask 077; tar -xzf -\n" + check + """
export TMPDIR="$PWD" HOME="$PWD" OSK_DATA="$PWD/data/"
timeout 20 ./test_app_quality
timeout 30 ./test_app_world
"""
    if not args.core_only:
        script += """
./make-scene ./probe
test -s ./probe/meshes.osk
test -s ./probe/world_tamriel.osk
echo 'Synthetic scene files created'
"""
    remote(script, archive.getvalue(), timeout=155)
finally:
    remote(f"set -eu; rm -rf -- {folder}; test ! -e {folder}; "
           "echo 'Temporary directory removed'; curl -fsS -m 3 http://127.0.0.1:1234/isIdle")
