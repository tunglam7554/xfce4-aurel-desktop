#!/usr/bin/env python3
"""Minimal stand-in for the LightDM daemon, for UI testing only.

Speaks the greeter pipe protocol, so the greeter uses the real liblightdm.
The password for every account is "secret". Nothing is really authenticated.

    Xephyr :2 -screen 1366x768 &
    DISPLAY=:2 tests/fake-lightdm.py [--select-user NAME] [--hide-users] \\
        [--guest] [--passwordless NAME] -- ./src/lightdm-gtk-greeter
"""
import argparse, os, struct, subprocess, sys, time

p = argparse.ArgumentParser()
p.add_argument("--select-user")
p.add_argument("--hide-users", action="store_true")
p.add_argument("--guest", action="store_true")
p.add_argument("--passwordless")
p.add_argument("greeter", nargs="+")
args = p.parse_args()

def log(*a): print("fake-lightdm:", *a, file=sys.stderr, flush=True)
def num(v): return struct.pack(">I", v)
def text(v): return num(len(v.encode())) + v.encode()

to_r, to_w = os.pipe()      # greeter -> server
from_r, from_w = os.pipe()  # server -> greeter
env = dict(os.environ, LIGHTDM_TO_SERVER_FD=str(to_w), LIGHTDM_FROM_SERVER_FD=str(from_r))
child = subprocess.Popen(args.greeter, env=env, pass_fds=(to_w, from_r))
os.close(to_w); os.close(from_r)

def read(n):
    data = b""
    while len(data) < n:
        chunk = os.read(to_r, n - len(data))
        if not chunk: sys.exit(child.wait())
        data += chunk
    return data

def send(kind, payload): os.write(from_w, num(kind) + num(len(payload)) + payload)

sequence, user = 0, ""
def prompt(style, message):
    send(1, num(sequence) + text(user) + num(1) + num(style) + text(message))
def end(code): send(2, num(sequence) + text(user) + num(code))

while True:
    kind, length = struct.unpack(">II", read(8))
    body = read(length)
    def take_num():
        global body
        v, = struct.unpack(">I", body[:4]); body = body[4:]; return v
    def take_text():
        global body
        n = take_num(); v = body[:n].decode(); body = body[n:]; return v

    if kind == 0:    # connect
        hints = {"default-session": "xfce"}
        if args.select_user: hints["select-user"] = args.select_user
        if args.hide_users: hints["hide-users"] = "true"
        if args.guest: hints["has-guest-account"] = "true"
        send(0, text("1.30.0") + b"".join(text(k) + text(v) for k, v in hints.items()))
    elif kind == 1:  # authenticate
        sequence, user = take_num(), take_text()
        log("AUTHENTICATE", repr(user))
        if not user: prompt(2, "login:")
        elif user == args.passwordless: end(0)
        else: prompt(1, "Password: ")
    elif kind == 2:  # guest
        sequence, user = take_num(), ""
        log("AUTHENTICATE_AS_GUEST"); end(0)
    elif kind == 3:  # response to a prompt
        take_num(); ok = take_text() == "secret"
        log("RESPOND for", repr(user), "->", "ok" if ok else "wrong")
        if not ok: time.sleep(1.0)
        end(0 if ok else 7)
    elif kind == 4:  # start session
        log("START_SESSION", repr(take_text()), "for", repr(user)); send(3, num(0))
    elif kind == 5:
        log("CANCEL_AUTHENTICATION")
    else:
        log("message", kind)
