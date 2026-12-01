#!/usr/bin/env python3
"""
Universal Coding-Agent Hook Bridge for ESP Rotary Hub.

Works with:
- Antigravity hooks (`hooks.json`: PreToolUse, PostToolUse, PreInvocation, Stop)
- Claude Code hooks (`~/.claude/settings.json`: PermissionRequest, PreToolUse, Notification, Stop)
- Any other IDE/CLI via `--platform <name> --event <state> --title ... --detail ...`

Reads the hook JSON payload from stdin, talks to the local Rotary Hub daemon
(http://127.0.0.1:48912), and prints the platform-appropriate JSON response to stdout.
Fails open (returns `ask` / `{}`) if the daemon or knob isn't running so it NEVER breaks your IDE!
"""

from __future__ import annotations

import argparse
import json
import sys
import urllib.error
import urllib.request
from typing import Any, Dict

DAEMON_URL = "http://127.0.0.1:48912"


def post_json(path: str, payload: Dict[str, Any], timeout: float = 2.0) -> Dict[str, Any] | None:
    data = json.dumps(payload).encode("utf-8")
    req = urllib.request.Request(
        f"{DAEMON_URL}{path}",
        data=data,
        headers={"Content-Type": "application/json"},
        method="POST",
    )
    try:
        with urllib.request.urlopen(req, timeout=timeout) as resp:
            return json.loads(resp.read().decode("utf-8"))
    except Exception:
        return None


def summarize_tool(tool_name: str, args: Any) -> str:
    if isinstance(args, dict):
        for key in ("CommandLine", "command"):
            if key in args and args[key]:
                return str(args[key])[:84]
        for key in ("Path", "file_path", "path"):
            if key in args and args[key]:
                val = str(args[key])
                # Show short tail (parent/file) so it fits cleanly on the round dial
                parts = [p for p in val.replace("\\", "/").split("/") if p]
                return "/".join(parts[-2:])[:72] if len(parts) >= 2 else val[:72]
        for key in ("query", "url", "Description", "Role"):
            if key in args and args[key]:
                return str(args[key])[:72]
        try:
            return json.dumps(args)[:72]
        except Exception:
            return ""
    return str(args or "")[:72]


def extract_question_text(args: Any) -> str:
    if isinstance(args, dict):
        qs = args.get("questions")
        if isinstance(qs, list) and qs and isinstance(qs[0], dict):
            q = qs[0].get("question") or qs[0].get("header")
            if q:
                return str(q)[:72]
        for key in ("question", "prompt", "message"):
            if args.get(key):
                return str(args[key])[:72]
    return "Waiting for your answer"


def extract_session_info(payload: Dict[str, Any], default_label: str) -> tuple[str, str]:
    """Return (session_id, short_process_label) so each running agent gets its own spoke."""
    sid = str(
        payload.get("conversationId")
        or payload.get("session_id")
        or payload.get("sessionId")
        or payload.get("conversation_id")
        or ""
    ).strip()[:36]

    folder = ""
    ws = payload.get("workspacePaths") or payload.get("workspace_paths")
    if isinstance(ws, list) and ws and ws[0]:
        folder = str(ws[0])
    elif payload.get("cwd"):
        folder = str(payload.get("cwd"))

    label = default_label
    if folder:
        parts = [p for p in folder.replace("\\", "/").split("/") if p]
        if parts:
            label = parts[-1][:18]
    return sid, label


def send_agent_event(
    platform: str,
    state: str,
    title: str,
    detail: str,
    session_id: str = "",
) -> None:
    body: Dict[str, Any] = {
        "platform": platform,
        "state": state,
        "title": title,
        "detail": detail,
    }
    if session_id:
        body["session_id"] = session_id
    post_json("/api/agent/event", body)


def handle_antigravity(payload: Dict[str, Any], interactive_approve: bool, approve_timeout: float) -> Dict[str, Any]:
    event = payload.get("hookEventName", "")
    sid, proc_label = extract_session_info(payload, "Antigravity")

    if event == "PreToolUse":
        tc = payload.get("toolCall", {})
        tool = tc.get("name", "tool")
        args = tc.get("args", {})

        if tool == "ask_question":
            q_text = extract_question_text(args)
            send_agent_event("antigravity", "waiting", proc_label, q_text, sid)
            return {"decision": "allow"}

        detail = summarize_tool(tool, args)
        action_detail = f"{tool}: {detail}" if detail else tool

        if interactive_approve:
            send_agent_event("antigravity", "waiting", proc_label, action_detail[:72], sid)
            res = post_json(
                "/api/agent/approve",
                {
                    "platform": "antigravity",
                    "tool": tool,
                    "detail": detail,
                    "timeout": approve_timeout,
                },
                timeout=approve_timeout + 3.0,
            )
            decision = (res or {}).get("decision", "ask")
            if decision == "allow":
                send_agent_event("antigravity", "working", proc_label, f"Running {tool}: {detail}"[:72], sid)
                return {"decision": "allow", "reason": "Approved on ESP Rotary Knob"}
            if decision == "deny":
                send_agent_event("antigravity", "idle", proc_label, f"Denied {tool}"[:72], sid)
                return {"decision": "deny", "reason": "Denied on ESP Rotary Knob"}
            return {"decision": "ask"}

        send_agent_event("antigravity", "working", proc_label, action_detail[:72], sid)
        return {"decision": "allow"}

    if event == "PostToolUse":
        tc = payload.get("toolCall", {})
        tool = tc.get("name", "tool")
        detail = summarize_tool(tool, tc.get("args", {}))
        err = payload.get("error")
        if err:
            send_agent_event("antigravity", "error", proc_label, f"{tool} failed: {err}"[:72], sid)
        else:
            send_agent_event("antigravity", "working", proc_label, f"Done {tool}: {detail}"[:72], sid)
        return {}

    if event == "SessionStart":
        send_agent_event("antigravity", "idle", proc_label, "Listening for prompts", sid)
        return {}

    if event == "PreInvocation":
        prompt = str(payload.get("lastUserInput") or "Thinking...")[:72]
        send_agent_event("antigravity", "working", proc_label, prompt, sid)
        return {}

    if event == "Stop":
        err = payload.get("error")
        if err:
            send_agent_event("antigravity", "error", proc_label, f"Error: {err}"[:72], sid)
        else:
            send_agent_event("antigravity", "done", proc_label, "Turn complete - press to focus", sid)
        return {"decision": "stop"}

    return {}


def handle_claude_code(payload: Dict[str, Any], event_override: str, interactive_approve: bool, approve_timeout: float) -> Dict[str, Any]:
    event = event_override or payload.get("hook_event_name", "")
    sid, proc_label = extract_session_info(payload, "Claude Code")

    if event in ("PermissionRequest", "PreToolUse"):
        tool = payload.get("tool_name", "Tool")
        tool_input = payload.get("tool_input", {})

        if tool == "AskUserQuestion":
            q_text = extract_question_text(tool_input)
            send_agent_event("claude-code", "waiting", proc_label, q_text, sid)
            return {}

        detail = summarize_tool(tool, tool_input)
        action_detail = f"{tool}: {detail}" if detail else tool

        if interactive_approve and event == "PermissionRequest":
            send_agent_event("claude-code", "waiting", proc_label, action_detail[:72], sid)
            res = post_json(
                "/api/agent/approve",
                {
                    "platform": "claude-code",
                    "tool": tool,
                    "detail": detail,
                    "timeout": approve_timeout,
                },
                timeout=approve_timeout + 3.0,
            )
            decision = (res or {}).get("decision", "ask")
            if decision in ("allow", "deny"):
                state = "working" if decision == "allow" else "idle"
                send_agent_event("claude-code", state, proc_label, f"{decision.title()} {tool}: {detail}"[:72], sid)
                return {
                    "hookSpecificOutput": {
                        "hookEventName": "PermissionRequest",
                        "decision": {"behavior": decision},
                    }
                }
            return {}

        send_agent_event("claude-code", "working", proc_label, action_detail[:72], sid)
        return {}

    if event == "Notification":
        msg = str(payload.get("message") or payload.get("title") or "Needs attention")[:72]
        send_agent_event("claude-code", "waiting", proc_label, msg, sid)
        return {}

    if event == "Stop":
        send_agent_event("claude-code", "done", proc_label, "Turn complete - press to focus", sid)
        return {}

    return {}


def main() -> None:
    parser = argparse.ArgumentParser(description="ESP Rotary Hub Coding Agent Hook Bridge")
    parser.add_argument("--platform", default="antigravity", choices=["antigravity", "claude-code", "generic"])
    parser.add_argument("--event", default="", help="Optional event name override")
    parser.add_argument("--approve", action="store_true", help="Wait for interactive approval on the knob")
    parser.add_argument("--timeout", type=float, default=25.0, help="Approval timeout in seconds")
    parser.add_argument("--title", default="", help="Title for generic events")
    parser.add_argument("--detail", default="", help="Detail for generic events")
    parser.add_argument("--session", default="", help="Optional session/process ID for separate dial spokes")
    args = parser.parse_args()

    if args.platform == "generic":
        send_agent_event(
            platform=args.event or "agent",
            state=args.event or "working",
            title=args.title,
            detail=args.detail,
            session_id=args.session,
        )
        return

    raw = sys.stdin.read().strip()
    try:
        payload = json.loads(raw) if raw else {}
    except Exception:
        payload = {}

    if args.platform == "antigravity":
        out = handle_antigravity(payload, args.approve, args.timeout)
    else:
        out = handle_claude_code(payload, args.event, args.approve, args.timeout)

    sys.stdout.write(json.dumps(out) + "\n")
    sys.stdout.flush()


if __name__ == "__main__":
    main()
