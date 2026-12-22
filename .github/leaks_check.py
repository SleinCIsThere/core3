#!/usr/bin/env python3
# OxC3(Oxsomi core 3), a general framework and toolset for cross-platform applications.
# Copyright (C) 2023 - 2026 Oxsomi / Nielsbishere (Niels Brunekreef)
#
# This program is free software: you can redistribute it and/or modify
# it under the terms of the GNU General Public License as published by
# the Free Software Foundation, either version 3 of the License, or
# (at your option) any later version.
#
# This program is distributed in the hope that it will be useful,
# but WITHOUT ANY WARRANTY; without even the implied warranty of
# MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.	See the
# GNU General Public License for more details.
#
# You should have received a copy of the GNU General Public License
# along with this program. If not, see https://github.com/Oxsomi/core3/blob/main/LICENSE.
# Be aware that GPL3 requires closed source products to be GPL3 too if released to the public.
# To prevent this a separate license will have to be requested at contact@osomi.net for a premium;
# This is called dual licensing.

# Runs every test of a ctest json listing under Apple's leaks tool and fails on any leak except the known DXC
# output blob one.

import json
import os
import re
import subprocess
import time
import sys

IGNORED = "hlsl::DxcCreateBlob"
STACK = re.compile(r"^STACK OF (\d+) INSTANCES? OF ", re.M)
SUMMARY = re.compile(r"^Process \d+: (\d+) leaks? for (\d+) total leaked bytes\.", re.M)

def analyse(text):

	# Returns (summary line or None, leaked stack groups that aren't ignored, ignored instance count).

	m = SUMMARY.search(text)

	if not m:
		return None, [], 0

	end = text.find("\nBinary Images:")
	body = text[m.end():end if end >= 0 else len(text)]
	parts = STACK.split(body)
	kept, ignored = [], 0

	for i in range(1, len(parts), 2):

		count, block = int(parts[i]), parts[i + 1]

		if IGNORED in block.split("====")[0]:
			ignored += count
		else:
			kept.append(block)

	# Leaks without a stack group can't be told apart, so they count.

	if int(m.group(1)) and len(parts) == 1:
		kept.append(body)

	return m.group(0), kept, ignored

def main():

	with open(sys.argv[1]) as f:
		tests = json.load(f).get("tests", [])

	if not tests:
		print("::error::the ctest listing has no tests")
		sys.exit(1)

	failed, lines, hangs = [], [], []

	for t in tests:

		env, cwd = dict(os.environ, MallocStackLogging="1"), None

		if any(p["name"] == "LABELS" and "leak_self_check" in p["value"] for p in t.get("properties", [])):
			print(f"skip {t['name']} (leaks on purpose)", flush=True)
			continue

		for p in t.get("properties", []):

			if p["name"] == "WORKING_DIRECTORY":
				cwd = p["value"]

			elif p["name"] == "ENVIRONMENT":
				for kv in p["value"]:
					k, _, v = kv.partition("=")
					env[k] = v

		print(f"start {t['name']} at {time.strftime('%H:%M:%S')}", flush=True)
		t0 = time.time()

		p = subprocess.Popen(
			["leaks", "--atExit", "--"] + t["command"], cwd=cwd, env=env,
			stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, errors="replace"
		)

		try:
			text, _ = p.communicate(timeout=60)
			rc = p.returncode

		except subprocess.TimeoutExpired:

			rc = "timeout"
			probe = os.path.join(os.environ.get("RUNNER_TEMP", "/tmp"), "leaks_probe")
			os.makedirs(probe, exist_ok=True)
			stacks, ps, kids = "", "", []

			try:
				kids = subprocess.run(["pgrep", "-P", str(p.pid)], capture_output=True, text=True, timeout=20).stdout.split()
				ps = subprocess.run(["ps", "-axo", "pid,ppid,stat,etime,command"], capture_output=True, text=True,
					timeout=20).stdout
			except Exception as ex:
				ps += f"ps failed: {ex!r}\n"

			for pid in [str(p.pid)] + kids:
				out = os.path.join(probe, f"sample_{t['name']}_{pid}.txt")
				try:
					subprocess.run(["sudo", "-n", "sample", pid, "2", "-file", out], capture_output=True, timeout=45)
					stacks += f"--- sample {pid}\n" + open(out, errors="replace").read()[:6000] + "\n"
				except Exception as ex:
					stacks += f"--- sample {pid}: {ex!r}\n"

			print(f"timeout in {t['name']}: leaks pid {p.pid}, children {kids}", flush=True)
			print(ps, flush=True)
			print(stacks, flush=True)

			for pid in kids:
				subprocess.run(["sudo", "-n", "kill", "-9", pid], capture_output=True)

			p.kill()
			try:
				text, _ = p.communicate(timeout=30)
			except Exception as ex:
				text = f"leaks did not exit after SIGKILL: {ex!r}"
			hangs.append((t["name"], ps, stacks, text[-3000:]))

		summary, kept, ignored = analyse(text)

		# leaks exits 1 when it found any leak, so 1 is fine when every leak was the ignored one.

		ok = summary is not None and not kept and (rc == 0 or (rc == 1 and ignored > 0))

		line = (
			f"{'ok  ' if ok else 'FAIL'} {t['name']}: rc {rc}, {summary or 'no leaks summary'}"
			f" ({ignored} DXC blob instances ignored) in {time.time() - t0:.1f} s"
		)
		print(line, flush=True)
		lines.append(line)

		if len(lines) % 4 == 0:
			print("::notice::" + " | ".join(lines[-4:]), flush=True)

		with open(os.environ.get("GITHUB_STEP_SUMMARY", os.devnull), "a") as f:
			f.write(line + "\n\n")

		if len(hangs) == 1 and rc == "timeout":
			name, ps, stacks, tail = hangs[0]
			with open(os.environ.get("GITHUB_STEP_SUMMARY", os.devnull), "a") as f:
				f.write(f"First hang: {name}\n\n```\n{ps}\n{tail}\n{stacks}\n```\n\n")
			print("::warning::first hang " + name + " ps: " + ps.replace("\n", " / ")[:1500], flush=True)
			print("::warning::first hang output tail: " + tail.replace("\n", " / ")[-1500:], flush=True)
			for part in stacks.split("--- sample ")[1:]:
				print("::warning::first hang sample " + part.replace("\n", " / ")[:6000], flush=True)

		if not ok:
			failed.append(t["name"])
			print(f"::group::full leaks report of {t['name']}")
			print(text)
			print("::endgroup::")
			print(f"::error::{t['name']} leaks memory ({len(kept)} stack groups besides the ignored one)")

	left = subprocess.run(["ps", "-axo", "pid,ppid,stat,etime,command"], capture_output=True, text=True).stdout
	print("processes left at the end:\n" + "\n".join(l for l in left.splitlines() if "leaks" in l or "OxC3" in l or "_test" in l), flush=True)

	if len(lines) % 4:
		print("::notice::" + " | ".join(lines[-(len(lines) % 4):]), flush=True)

	if failed:
		print("Leaking tests: " + ", ".join(failed))
		sys.exit(1)

if __name__ == "__main__":
	main()
