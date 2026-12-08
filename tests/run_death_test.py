#!/usr/bin/env python3
"""Run a program expected to abort; check its output matches a substring.

Usage: run_death_test.py <program> <expected-substring>
"""
import subprocess
import sys

proc = subprocess.run([sys.argv[1]], stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
out = proc.stdout.decode("utf-8", "replace")
if proc.returncode == 0:
    sys.exit("expected abnormal termination, got exit code 0\n" + out)
if sys.argv[2] not in out:
    sys.exit("output does not contain %r:\n%s" % (sys.argv[2], out))
if "NOT REACHED" in out:
    sys.exit("execution continued after the failed assertion")
print("death test ok (exit %d)" % proc.returncode)
