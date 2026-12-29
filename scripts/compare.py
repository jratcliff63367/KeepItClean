"""Run a local comparison and write an offline, self-contained HTML review."""
import argparse
from concurrent.futures import ThreadPoolExecutor
import json
from pathlib import Path
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[1]
EXAMPLES = ROOT / "examples"
TARGETS = json.loads((EXAMPLES / "targets.json").read_text(encoding="utf8"))


def run_voice(name, args):
    """Collect exactly one record per input, preserving withheld results."""
    command = [str(args.build / "voices"), str(args.port), name, str(args.count)]
    with subprocess.Popen(command, stdout=subprocess.PIPE, text=True, encoding="utf8") as process:
        rows = []
        for line in process.stdout:
            row = json.loads(line)
            print(f"{name} {row['id']:02} | {row['input']} -> "
                  f"{row['output'] or row['reason']} ({row['ms']:.1f} ms)", flush=True)
            rows.append(row)
        if process.wait() not in (0, 1):
            raise RuntimeError(f"{name} failed to run")
    return rows


def load_run(path):
    """Load a previous local capture without submitting any messages."""
    return {name: [json.loads(line) for line in (path / (name + ".jsonl")).read_text(
        encoding="utf8").splitlines()] for name in TARGETS}


def assemble(build, data, model, count, jobs):
    """Verify alignment against the hex corpus and annotate with actual detector evidence."""
    corpus = (EXAMPLES / "chat.hex").read_text(encoding="ascii")
    labels = subprocess.check_output([str(build / "screen"), "--evidence"],
                                     input=corpus, text=True).splitlines()
    items = []
    if set(data) != set(TARGETS) or any(len(v) != count for v in data.values()):
        raise ValueError("A complete run of every profile is required")
    for i, line in enumerate(corpus.splitlines()[:count]):
        category, code = line.split()
        original = bytes.fromhex(code).decode()
        strength, spans = labels[i].split()
        rows = []
        for name in TARGETS:
            r = data[name][i]
            if (r["id"], r["input"], r["category"], r["profile"]) != (i+1, original, category, name):
                raise ValueError(f"Mismatched case {i+1} in {name}")
            rows.append(r)
        items.append(dict(id=i+1, category=category, text=original, strength=strength,
                          spans=int(spans), rows=rows))
    return dict(model=model, jobs=jobs, items=items)


def write_report(path, primary, spotlight=()):
    """Embed inert JSON. Untrusted text reaches the DOM only via textContent."""
    payload = dict(primary=primary, spotlight=spotlight, targets=TARGETS)
    encoded = json.dumps(payload, ensure_ascii=True).replace("<", "\\u003c")
    template = (ROOT / "scripts/report.html").read_text(encoding="utf8")
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(template.replace("__CAPTURE__", encoded), encoding="utf8")


def main():
    """Build an HTML file, optionally adding a separate additional model comparisons."""
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--build", type=Path, default=ROOT / "out")
    parser.add_argument("--port", type=int, default=18080)
    parser.add_argument("--model", required=True, help="Display name of the loaded model")
    parser.add_argument("--jobs", type=int, default=1, choices=range(1, 8))
    parser.add_argument("--count", type=int, default=50, choices=range(1, 51))
    parser.add_argument("--output", type=Path, default=ROOT / "out/KeepItClean.html")
    parser.add_argument("--read", type=Path, help="Read previously captured profile JSONL files")
    parser.add_argument("--save", type=Path, help="Keep local records for a later comparison")
    parser.add_argument("--spotlight", type=Path, action="append", default=[], help="Additional seven-profile capture of leading cases")
    parser.add_argument("--spotlight-model", action="append", default=[])
    args = parser.parse_args()
    if len(args.spotlight) != len(args.spotlight_model):
        parser.error("Specify both spotlight options together")
    if args.read:
        data = load_run(args.read)
    else:
        with ThreadPoolExecutor(args.jobs) as pool:
            data = dict(zip(TARGETS, pool.map(lambda n: run_voice(n, args), TARGETS)))
    primary = assemble(args.build, data, args.model, args.count, args.jobs)
    if args.save:
        args.save.mkdir(exist_ok=True, parents=True)
        for name, rows in data.items():
            (args.save / (name + ".jsonl")).write_text(
                "".join(json.dumps(r) + "\n" for r in rows), encoding="utf8")
    other = []
    for path, name in zip(args.spotlight, args.spotlight_model):
        captured = load_run(path)
        length = len(next(iter(captured.values())))
        if not 1 <= length <= args.count:
            parser.error("Spotlight must cover a nonempty prefix of the main cases")
        other.append(assemble(args.build, captured, name, length, 1))
    write_report(args.output, primary, other)
    print(args.output)
    if any(r["reason"] in ("Timeout", "Unavailable") for rows in data.values() for r in rows):
        print("Transport failures recorded. Check the local server and concurrency.", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
