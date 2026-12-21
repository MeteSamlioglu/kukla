"""Talks to kukla-mcp like a client would. Usage: mcp_test.py <kukla-mcp> <examples folder>"""
import base64, json, pathlib, shutil, struct, subprocess, sys, tempfile

server, examples = sys.argv[1:]
with tempfile.TemporaryDirectory() as temp:
    root = pathlib.Path(temp) / "project"
    shutil.copytree(examples, root)
    (pathlib.Path(temp) / "secret.json").write_text((root / "mascot.kukla.json").read_text())
    process = subprocess.Popen([server, str(root)], stdin=subprocess.PIPE, stdout=subprocess.PIPE, text=True)

    def send(message):
        process.stdin.write((message if isinstance(message, str) else json.dumps(message)) + "\n")
        process.stdin.flush()
        return json.loads(process.stdout.readline())

    def request(method, params=None, version="2026-07-28"):
        params = dict(params or {})
        if version:
            params["_meta"] = {"io.modelcontextprotocol/protocolVersion": version}
        return send({"jsonrpc": "2.0", "id": 7, "method": method, "params": params})

    def tool(name, version="2026-07-28", **arguments):
        result = request("tools/call", {"name": name, "arguments": arguments}, version)["result"]
        return result["isError"], result["content"][0]

    # Current protocol.
    found = request("server/discover")["result"]
    assert found["supportedVersions"] == ["2026-07-28"] and found["resultType"] == "complete"
    assert request("tools/list", version="1900-01-01")["error"]["code"] == -32022
    names = [t["name"] for t in request("tools/list")["result"]["tools"]]
    assert names == ["create_skeleton", "read_skeleton", "apply_commands", "get_pose", "lint", "render"]

    # Older clients shake hands first and send a notification that gets no answer.
    old = request("initialize", {"protocolVersion": "2025-06-18", "capabilities": {}}, None)["result"]
    assert old["protocolVersion"] == "2025-06-18"
    process.stdin.write('{"jsonrpc":"2.0","method":"notifications/initialized"}\n')
    assert "resultType" not in request("tools/list", version=None)["result"]

    file = "mascot.kukla.json"
    key = {"op": "set_key", "animation": "idle", "bone": "hip", "channel": "y", "time": 0, "value": 12.5}
    assert tool("apply_commands", file=file, commands=[key])[0] is False
    assert '"value": 12.5' in tool("read_skeleton", file=file)[1]["text"]
    before = (root / file).read_text()
    failed, content = tool("apply_commands", file=file, commands=[key, {"op": "delete_bone", "name": "nope"}])
    assert failed and "nope" in content["text"] and (root / file).read_text() == before
    pose = json.loads(tool("get_pose", file=file, animation="idle")[1]["text"])
    assert pose[1]["name"] == "hip" and pose[1]["origin"] == [0, 142.5]
    assert "error" not in tool("lint", file=file)[1]["text"]

    failed, image = tool("render", file=file, animation="wave", frames=4, height=200)
    assert not failed and image["mimeType"] == "image/png"
    png = base64.b64decode(image["data"], validate=True)
    width, height = struct.unpack(">II", png[16:24])
    assert png[:4] == b"\x89PNG" and width == 3 * height

    # Only the project folder can be reached, also through image paths.
    for path in ("../secret.json", str(pathlib.Path(temp) / "secret.json")):
        failed, content = tool("read_skeleton", file=path)
        assert failed and "outside" in content["text"]
    assert not tool("create_skeleton", file="new.json")[0] and tool("create_skeleton", file="new.json")[0]
    tool("apply_commands", file="new.json", commands=[
        {"op": "create_bone", "name": "a"}, {"op": "create_slot", "name": "s", "bone": "a"},
        {"op": "set_attachment", "slot": "s", "name": "x", "image": "../../x.png", "width": 1, "height": 1}])
    failed, content = tool("render", file="new.json")
    assert failed and "outside" in content["text"]

    assert send("not json")["error"]["code"] == -32700
    assert request("nope")["error"]["code"] == -32601
    process.stdin.close()
    assert process.wait(10) == 0
print("ok")
