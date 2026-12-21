#!/usr/bin/env python3
"""Stands in for the Claude Code CLI in editor tests: makes one real tool call, then answers."""
import json, subprocess, sys

args = sys.argv[1:]
prompt = sys.stdin.read()
option = lambda name: args[args.index(name) + 1]
assert option("--tools") == "" and "--strict-mcp-config" in args

def emit(event):
    print(json.dumps({"session_id": "s1", **event}), flush=True)

if "fail" in prompt:
    print("plain text problem", flush=True)
    sys.exit(3)
server = json.loads(option("--mcp-config"))["mcpServers"]["kukla"]
file = prompt.split("Open file: ")[1].split(";")[0].split("]")[0]
commands = [{"op": "set_bone", "name": "root", "length": 77}]
call = {"jsonrpc": "2.0", "id": 1, "method": "tools/call",
        "params": {"name": "apply_commands", "arguments": {"file": file, "commands": commands}}}
emit({"type": "assistant", "message": {"content": [
    {"type": "tool_use", "name": "mcp__kukla__apply_commands", "input": {"commands": commands}}]}})
answer = subprocess.run([server["command"], *server["args"]], input=json.dumps(call) + "\n",
                        capture_output=True, text=True, check=True).stdout
assert not json.loads(answer)["result"]["isError"], answer
resumed = "--resume" in args and option("--resume") == "s1"
emit({"type": "assistant", "message": {"content": [{"type": "text", "text": "resumed" if resumed else "done"}]}})
emit({"type": "result", "is_error": False, "result": "done"})
