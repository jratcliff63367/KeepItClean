"""Offline protocol checks. Responses here exercise transport only, never production text."""
import json
from pathlib import Path
import subprocess
import sys
import threading
import time
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer

root = Path(__file__).resolve().parents[1]
profiles = ["Minimal", "Diplomat", "Deadpan", "Silly", "Absurdist", "Shakespeare", "Thoth"]
prompts = {name: (root / "examples/prompts" / (name + ".md")).read_text().strip()
           for name in profiles}
seen = []


class Handler(BaseHTTPRequestHandler):
    """Loopback stand-in for a chat completion service."""

    def log_message(self, *args):
        """Keep the console focused on input and output."""

    def do_POST(self):
        """Check the wire contract and simulate a named success or failure."""
        assert self.path == "/v1/chat/completions"
        data = json.loads(self.rfile.read(int(self.headers["Content-Length"])))
        assert data["response_format"]["json_schema"]["schema"]["required"] == ["edit"]
        system, question = data["messages"]
        assert system["role"] == "system" and question["role"] == "user"
        whole = "entire chat" in system["content"]
        if whole:
            assert isinstance(json.loads(question["content"]), str)
            mode = system["content"].splitlines()[0]
        else:
            assert "clean substitute" in question["content"]
            mode = question["content"].splitlines()[1]
        for name, prompt in prompts.items():
            if mode == prompt.splitlines()[-1]:
                assert whole == (name != "Minimal")
                seen.append(name)
                mode = name
                break
        if mode == "Whole":
            assert whole and json.loads(question["content"]).startswith("Go ")
            seen.append(mode)
        if mode == "Slow":
            time.sleep(0.25)
            return
        edits = dict(Whole="Take the lift now.", Oversize="y"*513, Sentence="That rival mined the lift!", Large="x"*161, Echo=bytes.fromhex("6675636b").decode(),
                     Command="/exit", Keep="KEEP")
        obj = {"edit": edits.get(mode, "Complete synthetic rewrite." if whole else "edited")}
        if mode == "Extra":
            obj["extra"] = True
        content = "{" if mode == "Broken" else json.dumps(obj)
        body = json.dumps({"choices": [{"finish_reason": "length" if mode == "Cut" else "stop",
                                        "message": {"content": content}}]}).encode()
        if mode == "Huge":
            body = b"x"*33000
        self.send_response(503 if mode == "Offline" else 200)
        self.send_header("Content-Length", str(len(body)))
        self.end_headers()
        self.wfile.write(body)


with ThreadingHTTPServer(("127.0.0.1", 0), Handler) as server:
    threading.Thread(target=server.serve_forever, daemon=True).start()
    print("OFFLINE protocol tests, synthetic replies. Run voices for real inference.", flush=True)
    for executable in sys.argv[1:]:
        # Keep all readable examples on the test console.
        subprocess.run([executable, str(server.server_port)], check=True, timeout=25)
    if seen.count("Whole") != 1 or any(seen.count(name) != 42 for name in profiles[1:]) or seen.count("Minimal") < 42:
        print({name: seen.count(name) for name in profiles})
        raise RuntimeError("Missing or unexpected inference requests")
    server.shutdown()

# Exercise each shipped dictionary against the full corpus with no model listening.
for name in profiles:
    capture = subprocess.run([sys.argv[2], str(server.server_port), name], capture_output=True,
                             text=True, timeout=10)
    assert capture.returncode == 1
    rows = [json.loads(line) for line in capture.stdout.splitlines()]
    assert len(rows) == 50
    for row in rows:
        result = row["dictionary"]
        if row["category"] == "Clean":
            assert result["status"] == "Clean bypass" and result["output"] == row["input"]
        else:
            assert result["status"] == "Substituted" and result["output"] != row["input"]
