"""Offline end-to-end report checks, including untrusted chat and partial captures."""
import importlib.util
import json
from pathlib import Path
import re
import sys
import tempfile

root = Path(__file__).resolve().parents[1]
spec = importlib.util.spec_from_file_location("compare", root / "scripts/compare.py")
compare = importlib.util.module_from_spec(spec)
spec.loader.exec_module(compare)
rows = (root / "examples/chat.hex").read_text().splitlines()
probe = "</script><script>throw 1</script>"
samples = {}
for profile in compare.TARGETS:
    samples[profile] = []
    for i, row in enumerate(rows):
        group, code = row.split()
        samples[profile].append(dict(profile=profile, id=i+1, input=bytes.fromhex(code).decode(),
                                     category=group, output=probe, status="Edited",
                                     ms=10, queued=True, reason="",
                                     dictionary=dict(output=probe, us=10, status="Substituted", reason="")))
run = compare.assemble(Path(sys.argv[1]), samples, "fixture", 50, 1)
assert all((case["strength"] == "Clear") == (case["category"] == "Clean") for case in run["items"])
with tempfile.TemporaryDirectory() as folder:
    path = Path(folder) / "local.html"
    compare.write_report(path, run)
    html = path.read_text(encoding="utf8")
    assert probe not in html and "Dictionary only" in html
    report = json.loads(re.search(r'id="capture">(.*?)</script>', html).group(1))
    assert report["primary"] == run
    assert sum(len(case["rows"]) for case in run["items"]) == 350
samples["Minimal"].pop()
try:
    compare.assemble(Path(sys.argv[1]), samples, "fixture", 50, 1)
except ValueError:
    pass
else:
    raise RuntimeError("Accepted a truncated capture")
