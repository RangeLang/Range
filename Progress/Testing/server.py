"""Offline Codex app-server fixture. No model, network or private sessions."""
import json
import os
import sys

assert os.path.basename(os.getcwd()) == "with spaces"


def read(method):
    packet = json.loads(input())
    assert packet["method"] == method, packet
    return packet


def emit(**fields):
    print(json.dumps(fields), flush=True)


def reply(request, **fields):
    emit(id=request["id"], result=fields)


def event(method, **fields):
    emit(method=method, params=dict(threadId="thread-123", **fields))


reply(read("initialize"), userAgent="fixture")
read("initialized")
thread = json.loads(input())
params = thread["params"]
assert params["model"] == "test-model" and os.path.samefile(params["cwd"], os.getcwd()), params
if thread["method"] == "thread/resume":
    assert params["threadId"] == "thread-123"
else:
    assert thread["method"] == "thread/start"
reply(thread, thread=dict(id="thread-123"))
start = read("turn/start")
assert start["params"]["threadId"] == "thread-123"
prompt = start["params"]["input"][0]["text"]
turn = "turn-001"
reply(start, turn=dict(id=turn, status="inProgress"))
answer = "codex reply" if prompt == "hello" else "reply " + prompt
status = "completed"
if prompt in ("wait", "reject"):
    steer = read("turn/steer")
    assert steer["params"]["threadId"] == "thread-123"
    assert steer["params"]["expectedTurnId"] == turn
    if prompt == "reject":
        emit(id=steer["id"], error=dict(code=-1, message="Turn ended"))
    else:
        reply(steer, turnId=turn)
        answer = "steered " + steer["params"]["input"][0]["text"]
elif prompt == "interrupt":
    cancel = read("turn/interrupt")
    assert cancel["params"] == dict(threadId="thread-123", turnId=turn)
    reply(cancel)
    status = "interrupted"
elif prompt == "fail":
    status = "failed"

if status == "completed":
    event("item/agentMessage/delta", turnId=turn, delta="partial")
    event("item/completed", turnId=turn, item=dict(type="agentMessage", text=answer))
event("turn/completed", turn=dict(status=status, id=turn, error=dict(message="offline") if status == "failed" else None))
assert sys.stdin.read() == ""
