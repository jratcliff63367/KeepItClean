"""Offline protocol checks. Responses here exercise transport only, never production text."""
import json
from pathlib import Path
import subprocess
import sys
import threading
import time
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer

profiles = {"Thoth": "ibis", "Humor": "waffle", "Direct": "rival", "Dry": "participant"}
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
        assert "clean substitute" in question["content"]
        mode = question["content"].splitlines()[1]
        for name in profiles:
            if mode == (Path(__file__).resolve().parents[1] / "examples/prompts" / (name+".md")).read_text().strip():
                mode = name
                break
        if mode in profiles:
            seen.append(mode)
        if mode == "Slow":
            time.sleep(0.25)
            return
        edits = dict(profiles, Sentence="That rival mined the lift!", Large="x"*161, Echo=bytes.fromhex("6675636b").decode(),
                     Command="/exit", Keep="KEEP")
        obj = {"edit": edits.get(mode, "edited")}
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
        subprocess.run([executable, str(server.server_port)], check=True, timeout=15)
    if seen != [name for name in profiles for _ in range(2)]:
        raise RuntimeError("Missing or unexpected inference requests")
    server.shutdown()
