#!/usr/bin/env python3
# Runs every test from a ctest json listing under Apple's leaks tool and fails on any leak that isn't the
# known DXC output blob one: leaks has no way to exclude a leak by the frames of its allocation stack.

import json, os, re, subprocess, sys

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
	if int(m.group(1)) and len(parts) == 1:
		kept.append(body)	# leaks without a stack group: can't tell what they are, so they count
	return m.group(0), kept, ignored


def main():
	failed = []
	for t in json.load(open(sys.argv[1]))["tests"]:
		env, cwd = dict(os.environ, MallocStackLogging="1"), None
		for p in t.get("properties", []):
			if p["name"] == "WORKING_DIRECTORY":
				cwd = p["value"]
			elif p["name"] == "ENVIRONMENT":
				for kv in p["value"]:
					k, _, v = kv.partition("=")
					env[k] = v
		try:
			r = subprocess.run(["leaks", "--atExit", "--"] + t["command"], cwd=cwd, env=env,
				capture_output=True, text=True, errors="replace", timeout=1500)
			rc, text = r.returncode, r.stdout + r.stderr
		except subprocess.TimeoutExpired as e:
			rc, text = "timeout", str(e.stdout) + str(e.stderr)
		summary, kept, ignored = analyse(text)
		# leaks exits 1 when it found any leak, so rc 1 is fine when every leak was the ignored one.
		ok = summary is not None and not kept and rc in (0, 1 if ignored else 0)
		print(f"{'ok  ' if ok else 'FAIL'} {t['name']}: rc {rc}, {summary or 'no leaks summary'}"
			f" ({ignored} DXC blob instances ignored)", flush=True)
		if not ok:
			failed.append(t["name"])
			print(f"::group::full leaks report of {t['name']}")
			print(text)
			print("::endgroup::")
			print(f"::error::{t['name']} leaks memory ({len(kept)} stack groups besides the ignored one)")
	if failed:
		print("Leaking tests: " + ", ".join(failed))
		sys.exit(1)


main()
