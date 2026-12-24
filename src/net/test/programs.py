#!/usr/bin/env python3
"""
The Mega-DOS network programs (ping, ntp, wget), built for the host (make),
run against server.c over the simulated line (run.py), each case checked.

    ./programs.py               # at 115200 baud
    ./programs.py --noise 5000  # with a corrupted byte in 5000
"""
import argparse, os, re, subprocess, sys, tempfile

ap = argparse.ArgumentParser()
ap.add_argument("--baud", default="115200")
ap.add_argument("--noise", default="0")
args = ap.parse_args()

here = os.path.dirname(os.path.abspath(__file__))
work = tempfile.mkdtemp(prefix="nettest-")
failures = 0

def test_bytes(n):
    return bytes(((i * 13) + (i >> 9)) & 0xff for i in range(n))

def run(argv, env=None):
    cmd = [os.path.join(here, "run.py"), "--quiet", "--baud", args.baud, "--noise", args.noise,
           os.path.join(here, argv[0])] + argv[1:]
    p = subprocess.run(cmd, cwd=work, capture_output=True, text=True, timeout=600,
                       env=dict(os.environ, **(env or {})))
    return p.returncode, p.stdout

def check(name, ok, out=""):
    global failures
    print("  %-5s %s" % ("ok" if ok else "FAIL", name))
    if not ok:
        failures += 1
        print("        " + out.strip().replace("\n", "\n        "))

def file_is(name, data):
    path = os.path.join(work, name)
    return os.path.exists(path) and open(path, "rb").read() == data

def gone(name):
    return not os.path.exists(os.path.join(work, name))

# ping
rc, out = run(["ping", "-c", "3", "www.test"])
check("ping www.test", rc == 0 and "3 received" in out, out)
rc, out = run(["ping", "-c", "2", "-W", "500", "10.42.0.99"])
check("ping nobody: exit 1, 0 received", rc == 1 and "0 received" in out, out)
rc, out = run(["ping", "nosuch.test"])
check("ping an unknown name", rc == 1 and "host not found" in out, out)

# ntp
rc, out = run(["ntp", "ntp.test"], {"NET_TEST_RTC_OFFSET": "-5"})
m = re.search(r"RTC set to \d+, ([+-]\d+) ms", out)
check("ntp sets the RTC, to within 20ms", rc == 0 and m is not None and abs(int(m.group(1))) <= 20
      and "5 seconds slow" in out, out)
rc, out = run(["ntp", "-n", "-o", "-5:30", "ntp.test"])
check("ntp -n -o -5:30: shows, doesn't set", rc == 0 and "RTC set" not in out and "RTC time" in out, out)
rc, out = run(["ntp", "-o", "x", "ntp.test"])
check("ntp: a bad offset", rc == 2, out)

# wget
rc, out = run(["wget", "http://www.test/small"])
check("wget /small", rc == 0 and file_is("small", b"hello, world\n"), out)
rc, out = run(["wget", "-O", "big.bin", "http://www.test/big"])
check("wget /big (50000 bytes, Content-Length)", rc == 0 and file_is("big.bin", test_bytes(50000)), out)
rc, out = run(["wget", "-q", "http://www.test/chunked"])
check("wget /chunked (30000 bytes)", rc == 0 and file_is("chunked", test_bytes(30000)), out)
rc, out = run(["wget", "http://www.test/eof"])
check("wget /eof (no length: to the end)", rc == 0 and file_is("eof", test_bytes(10000)), out)
rc, out = run(["wget", "-O", "r.txt", "http://www.test/redirect"])
check("wget a redirect to a path", rc == 0 and file_is("r.txt", b"hello, world\n") and "HTTP 302" in out, out)
rc, out = run(["wget", "-O", "ra.bin", "http://www.test:80/redirect-abs"])
check("wget a redirect to a URL", rc == 0 and file_is("ra.bin", test_bytes(50000)), out)
rc, out = run(["wget", "-O", "loop", "http://www.test/loop"])
check("wget a redirect loop: gives up", rc == 1 and "more than 5 redirects" in out and gone("loop"), out)
rc, out = run(["wget", "http://www.test/missing"])
check("wget a 404: no file", rc == 1 and "HTTP 404" in out and gone("missing"), out)
rc, out = run(["wget", "http://www.test:81/small"])
check("wget a closed port", rc == 1 and "refused" in out, out)
rc, out = run(["wget", "https://www.test/small"])
check("wget https: explains", rc == 1 and "no HTTPS" in out, out)
rc, out = run(["wget", "-O", "-", "http://www.test/small"])
check("wget -O - (to the console)", rc == 0 and "hello, world" in out, out)
rc, out = run(["wget", "http://www.test"])
check("wget with no path: index.htm (a 404 here)", rc == 1 and "HTTP 404" in out, out)

print("%s: %d failure%s" % ("FAILED" if failures else "PASSED", failures, "" if failures == 1 else "s"))
sys.exit(1 if failures else 0)
