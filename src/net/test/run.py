#!/usr/bin/env python3
"""
Run the libnet test: client (libnet, as a Mega-DOS program uses it) and
server (a PPP server, as the WT32-ETH01 router is), joined by a "serial
line" that this script carries: at --baud bytes/10 a second each way, and
with --noise, a byte in that many changed now and then, to see PPP and TCP
recover.

    ./run.py                    # 115200 baud, no noise
    ./run.py --baud 0           # as fast as it goes
    ./run.py --noise 2000       # 1 byte in 2000 corrupted
"""
import argparse, os, random, socket, subprocess, sys, threading, time

ap = argparse.ArgumentParser()
ap.add_argument("--baud", type=int, default=115200)
ap.add_argument("--noise", type=int, default=0, help="corrupt 1 byte in N (0: none)")
ap.add_argument("--seed", type=int, default=1)
ap.add_argument("--timeout", type=int, default=300)
ap.add_argument("--trace", action="store_true", help="print what the line carries")
ap.add_argument("--quiet", action="store_true", help="no line statistics at the end")
ap.add_argument("client", nargs=argparse.REMAINDER, help="the client to run, and its arguments (default ./client)")
args = ap.parse_args()
random.seed(args.seed)

here = os.path.dirname(os.path.abspath(__file__))
c_end, c_wire = socket.socketpair()
s_end, s_wire = socket.socketpair()
stats = {"bytes": 0, "corrupted": 0}

def carry(src, dst, name):
    """src -> dst, at the line's speed, with the noise"""
    rate = args.baud / 10.0
    t = time.monotonic()
    while True:
        try:
            data = src.recv(256)
        except OSError:
            break
        if not data:
            break
        if args.noise:
            b = bytearray(data)
            for i in range(len(b)):
                if random.randrange(args.noise) == 0:
                    b[i] ^= 1 << random.randrange(8)
                    stats["corrupted"] += 1
            data = bytes(b)
        stats["bytes"] += len(data)
        if args.trace:
            print("%7.3f %s %s" % (time.monotonic() - T0, name, data.hex()), flush=True)
        if rate:
            t = max(t, time.monotonic()) + len(data) / rate
            delay = t - time.monotonic()
            if delay > 0:
                time.sleep(delay)
        try:
            dst.sendall(data)
        except OSError:
            break
    try:
        dst.shutdown(socket.SHUT_WR)
    except OSError:
        pass

T0 = time.monotonic()
for a, b, name in ((c_wire, s_wire, "c>s"), (s_wire, c_wire, "s>c")):
    threading.Thread(target=carry, args=(a, b, name), daemon=True).start()

def start(cmd, sock, quiet=False):
    env = dict(os.environ, NET_TEST_FD=str(sock.fileno()))
    out = subprocess.DEVNULL if quiet else None
    return subprocess.Popen(cmd, env=env, pass_fds=(sock.fileno(),), stdout=out)

server = start([os.path.join(here, "server")], s_end, quiet=args.quiet)
time.sleep(0.2)
client = start(args.client or [os.path.join(here, "client")], c_end)
try:
    rc = client.wait(timeout=args.timeout)
except subprocess.TimeoutExpired:
    client.kill()
    rc = 124
    print("TIMED OUT")
server.kill()
if not args.quiet:
    print("line: %d bytes carried, %d corrupted" % (stats["bytes"], stats["corrupted"]))
sys.exit(rc)
