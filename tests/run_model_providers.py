#!/usr/bin/env python3
"""Test production provider adapters over real loopback HTTP; no real model or account calls."""
import argparse
import collections
import http.server
import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import threading
import time


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--axon", type=Path, required=True)
    args = parser.parse_args()
    axon = args.axon.resolve()
    if not axon.is_file():
        parser.error("Missing Axon executable")
    root = Path(__file__).resolve().parents[1]
    secrets = {name: f"axon-fixture-{name}-credential-CANARY" for name in ("openai", "anthropic", "gemini")}
    secrets["openai-alt"] = "axon-fixture-openai-alt-credential-CANARY"
    requests = collections.Counter()
    problems = []
    lock = threading.Lock()
    # Axon bounds its pool by hardware_concurrency and guarantees at least two workers.
    # Requiring all four branches to rendezvous deadlocks a two/three-worker runner.
    # Paired waves still require real overlap and keep all four provider requests covered.
    barrier = threading.Barrier(2)
    same_provider_barrier = threading.Barrier(2)

    class Handler(http.server.BaseHTTPRequestHandler):
        protocol_version = "HTTP/1.1"

        def log_message(self, *_):
            pass

        def reply(self, value, status=200, raw=False, truncated=False):
            data = value.encode() if raw else json.dumps(value, ensure_ascii=False).encode()
            self.send_response(status)
            self.send_header("Content-Type", "application/json")
            self.send_header("Content-Length", str(len(data) + (10 if truncated else 0)))
            if status == 302:
                self.send_header("Location", "/capture")
            self.send_header("Connection", "close")
            self.end_headers()
            try:
                self.wfile.write(data)
            except (BrokenPipeError, ConnectionResetError, OSError):
                pass
            self.close_connection = True

        def do_GET(self):
            with lock:
                requests[("get", self.path)] += 1
            self.reply({"unexpected": True}, 500)

        def do_POST(self):
            try:
                provider = self.path.split("/")[1]
                assert provider in ("openai", "anthropic", "gemini", "ollama"), "unexpected provider route"
                suffix = {"openai": "/openai/v1/responses", "anthropic": "/anthropic/v1/messages",
                          "gemini": "/gemini/v1beta/models/fixture-gemini:generateContent", "ollama": "/ollama/api/chat"}[provider]
                assert self.path == suffix, "wrong endpoint or credential in URL"
                data = json.loads(self.rfile.read(int(self.headers["Content-Length"])))
                assert "request_timeout" not in data and "api_key_env" not in data, "transport settings leaked into payload"
                if provider != "ollama":
                    header = {"openai": "Authorization", "anthropic": "x-api-key", "gemini": "x-goog-api-key"}[provider]
                    expected = ("Bearer " if provider == "openai" else "") + secrets["openai-alt" if data.get("model") == "fixture-openai-alt" else provider]
                    assert self.headers.get(header) == expected, "credential routing"
                    assert "options" not in data, "local hardware options leaked to remote provider"
                if provider == "openai":
                    assert data["store"] is False and data["stream"] is False, "stateless Responses contract"
                    if data["input"][-1]["content"] == "sampling":
                        assert data.get("temperature") == 0.25, "explicit sampling value"
                    else:
                        assert "temperature" not in data, "implicit temperature sent to remote model"
                    assert isinstance(data["instructions"], str), "system instructions"
                    assert data["max_output_tokens"] > 0, "output budget mapping"
                    user = data["input"][-1]["content"]
                elif provider == "anthropic":
                    assert self.headers.get("anthropic-version") == "2026-10-21", "API version routing"
                    assert "temperature" not in data and data["stream"] is False, "unsupported Anthropic settings"
                    assert isinstance(data["system"], str) and data["max_tokens"] == 128, "Anthropic prompt/budget mapping"
                    user = data["messages"][-1]["content"]
                elif provider == "gemini":
                    assert "model" not in data, "Gemini model belongs in route"
                    assert data["generationConfig"]["maxOutputTokens"] == 128, "Gemini output budget"
                    assert "temperature" not in data["generationConfig"], "implicit Gemini sampling"
                    assert data["systemInstruction"]["parts"][0]["text"], "Gemini system instruction"
                    user = data["contents"][-1]["parts"][0]["text"]
                else:
                    assert self.headers.get("Authorization") is None, "cloud key leaked to Ollama"
                    assert data["model"] == "fixture-ollama" and data["stream"] is False, "Ollama envelope"
                    opts = data["options"]
                    assert opts["num_gpu"] == 0 and opts["num_ctx"] == 2048 and opts["num_batch"] == 64, "Ollama compute options"
                    assert opts["temperature"] == 0.1 and opts["f16_kv"] is True, "Ollama generation options"
                    user = data["messages"][-1]["content"]
                assert isinstance(user, str), "user context type"
                with lock:
                    requests[(provider, user)] += 1
                if user.startswith("parallel-"):
                    barrier.wait(timeout=8)
                if user.startswith("same-"):
                    same_provider_barrier.wait(timeout=8)
                if user == "slow":
                    time.sleep(0.25)
                if user.startswith("status-"):
                    self.reply({"error": {"message": secrets["openai"] + " NEVER_PRINT_PROVIDER_BODY"}}, int(user[7:]))
                    return
                if user == "bad-json":
                    self.reply("{invalid", raw=True)
                    return
                if user == "truncated":
                    self.reply("{}", raw=True, truncated=True)
                    return
                if provider == "openai":
                    result = {"status": "completed", "output": [{"type": "reasoning"},
                              {"type": "message", "role": "assistant", "content": [
                                  {"type": "output_text", "text": "openai:"}, {"type": "output_text", "text": user}]}],
                              "usage": {"input_tokens": 7, "output_tokens": 3}}
                    if user == "missing-text":
                        result["output"] = []
                    elif user == "tool-call":
                        result["output"] = [{"type": "function_call"}]
                    elif user == "refusal":
                        result["output"][1]["content"] = [{"type": "refusal", "refusal": "blocked"}]
                    elif user == "incomplete":
                        result["status"] = "incomplete"
                    elif user == "invalid-usage":
                        result["usage"]["input_tokens"] = -1
                    elif user == "large":
                        result["output"][1]["content"][0]["text"] = "x" * 4096
                elif provider == "anthropic":
                    result = {"type": "message", "role": "assistant", "stop_reason": "end_turn",
                              "content": [{"type": "text", "text": "anthropic:"}, {"type": "text", "text": user}],
                              "usage": {"input_tokens": 7, "output_tokens": 3}}
                    if user == "tool-call":
                        result["stop_reason"] = "tool_use"
                    elif user == "incomplete":
                        result["stop_reason"] = "max_tokens"
                elif provider == "gemini":
                    parts = [{"text": "NEVER_EXPOSE_THOUGHT", "thought": True}, {"text": "gemini:"}, {"text": user}]
                    if user == "tool-call":
                        parts = [{"functionCall": {"name": "unsupported"}}]
                    result = {"candidates": [{"content": {"role": "model", "parts": parts}, "finishReason": "STOP"}],
                              "usageMetadata": {"promptTokenCount": 7, "candidatesTokenCount": 3}}
                    if user == "blocked":
                        result = {"promptFeedback": {"blockReason": "SAFETY"}}
                else:
                    result = {"message": {"role": "assistant", "content": "ollama:" + user},
                              "done": True, "done_reason": "stop", "prompt_eval_count": 7, "eval_count": 3}
                self.reply(result)
            except Exception as error:
                with lock:
                    problems.append(type(error).__name__ + ": " + str(error))
                self.reply({"error": "fixture contract failed"}, 500)

    server = http.server.ThreadingHTTPServer(("127.0.0.1", 0), Handler)
    server.daemon_threads = True
    thread = threading.Thread(target=server.serve_forever, daemon=True)
    thread.start()
    env = dict(os.environ, AXON_PYTHON=sys.executable, NO_PROXY="127.0.0.1,localhost", no_proxy="127.0.0.1,localhost")
    for name in ("openai", "anthropic", "gemini", "ollama"):
        env[f"AXON_TEST_{name.upper()}_URL"] = f"http://127.0.0.1:{server.server_port}/{name}" + ("/v1" if name in ("openai", "anthropic") else "/v1beta" if name == "gemini" else "")
        if name != "ollama":
            env[f"AXON_TEST_{name.upper()}_KEY"] = secrets[name]
            env[{"openai": "OPENAI_API_KEY", "anthropic": "ANTHROPIC_API_KEY", "gemini": "GEMINI_API_KEY"}[name]] = secrets[name]
    env["AXON_TEST_OPENAI_ALT_KEY"] = secrets["openai-alt"]
    for name in ("AXON_TEST_UNSET_KEY", "AXON_TEST_UNSET_URL"):
        env.pop(name, None)
    try:
        with tempfile.TemporaryDirectory(prefix="axon model provider acceptance ") as folder:
            cwd = Path(folder)
            def run(path, marker, status=0, timeout=35):
                result = subprocess.run([str(axon), "run", str(path)], cwd=cwd, env=env,
                                        stdin=subprocess.DEVNULL, capture_output=True, text=True,
                                        encoding="utf-8", errors="replace", timeout=timeout)
                output = result.stdout + result.stderr
                if any(secret in output for secret in secrets.values()) or any(canary in output for canary in ("NEVER_PRINT_PROVIDER_BODY", "NEVER_EXPOSE_THOUGHT")):
                    raise RuntimeError("Credential, provider error body or thought text reached diagnostics")
                if result.returncode != status or marker not in output:
                    print(output, flush=True)
                    if problems:
                        # Exception types identify fixture failures without exposing request/secret data.
                        with lock:
                            categories = ", ".join(item.split(":", 1)[0] for item in problems)
                        print("Fixture failure categories: " + categories, flush=True)
                    raise RuntimeError(f"Unexpected model acceptance result: {path.name}")
                return output
            example = root / "examples/validation/model_providers.axon"
            for label, newline in [("LF", b"\n"), ("CRLF", b"\r\n")]:
                target = cwd / f"model_providers-{label}.axon"
                data = example.read_bytes().replace(b"\r\n", b"\n")
                target.write_bytes(data.replace(b"\n", newline))
                print(run(target, "PASS model provider protocol acceptance"), end="", flush=True)
                print(f"PASS {label}: complete model protocol acceptance", flush=True)
            live = cwd / "model_providers_live-preparation.axon"
            live.write_text((root / "examples/validation/model_providers_live.axon").read_text(encoding="utf-8")
                            .replace('selected="ollama"', 'selected="prepare"'), encoding="utf-8")
            before = sum(requests.values())
            run(live, "Two verified services processed 42 events")
            if sum(requests.values()) != before:
                raise RuntimeError("Unused cloud agent configuration contacted a service")
            for status in (401, 403, 429, 503, 302):
                if requests[("openai", f"status-{status}")] != 2:
                    raise RuntimeError("A failed provider call was replayed")
            if requests[("openai", "must-not-send")] or any(key[1] == "/capture" for key in requests):
                raise RuntimeError("Missing credentials or redirect target sent a request")
            base = 'provider openai model fixture-openai '
            bad = [
                ("missing model", 'provider openai'),
                ("duplicate provider", base+'provider openai'),
                ("duplicate model", base+'model other'),
                ("inline credential", base+'api_key="INLINE_CREDENTIAL_CANARY"'),
                ("duplicate option", base+'request_timeout=1 request_timeout=2'),
                ("empty model", 'provider openai model ""'),
                ("wrong timeout type", base+'request_timeout="1"'),
                ("negative timeout", base+'request_timeout=-1'),
                ("fractional tokens", base+'max_tokens=1.5'),
                ("zero response budget", base+'max_response_bytes=0'),
                ("wrong response budget", base+'max_response_bytes="100"'),
                ("conflicting endpoint", base+'base_url="https://example.com" base_url_env="SERVICE"'),
                ("unsafe plaintext", base+'base_url="http://example.com"'),
                ("embedded URL credential", base+'base_url="https://user:password@example.com/v1"'),
                ("URL query", base+'base_url="https://example.com/v1?key=secret"'),
                ("invalid key reference", base+'api_key_env="NOT VALID"'),
                ("remote GPU", base+'num_gpu=0'),
                ("remote compute", base+'compute="cpu"'),
                ("wrong temperature", base+'temperature="zero"'),
                ("wrong API version provider", base+'api_version="2026-10-21"'),
                ("unsupported Anthropic sampling", 'provider anthropic model fixture-anthropic temperature=0.5'),
                ("unsupported Anthropic version", 'provider anthropic model fixture-anthropic api_version="invalid"'),
                ("wrong local compute", 'provider ollama model fixture compute="invalid"'),
                ("wrong local bool", 'provider ollama model fixture f16_kv="true"'),
            ]
            for i, (label, fields) in enumerate(bad):
                path = cwd / f"invalid-{i}.axon"
                path.write_text('flow F {debug=false}\nagent Invalid {'+fields+'}\nmain {print("SHOULD_NOT_RUN")}\n', encoding="utf-8")
                output = run(path, "ProviderConfigError:", status=1)
                if "SHOULD_NOT_RUN" in output or "INLINE_CREDENTIAL_CANARY" in output:
                    raise RuntimeError(f"Invalid configuration ran main or leaked a credential: {label}")
            # Validate parent flow deadline using a long per-request timeout: child cannot extend parent.
            path = cwd / "parent-timeout.axon"
            path.write_text('flow F {debug=false timeout=0.1}\nagent A {'+base+'base_url_env="AXON_TEST_OPENAI_URL" api_key_env="AXON_TEST_OPENAI_KEY" request_timeout=5 task T {prompt=["wait"]}}\nmain {A("slow") print("SHOULD_NOT_RUN")}\n', encoding="utf-8")
            output = run(path, "TimeoutError: flow", status=1)
            if "SHOULD_NOT_RUN" in output:
                raise RuntimeError("Parent deadline did not stop execution")
            if problems:
                raise RuntimeError("Protocol fixture assertion failed: " + "; ".join(problems))
            print(f"PASS model harness: four real HTTP protocols, parallel overlap, no replay, deferred secrets and {len(bad)} invalid configurations")
    finally:
        server.shutdown()
        server.server_close()
        thread.join(timeout=3)


if __name__ == "__main__":
    main()
