#!/usr/bin/env python3
"""Serve the owner's GitHub contribution calendar to the Lin Passport badge.

The ESP32-C3 badge has no PSRAM and keeps its RAM for LVGL, audio and the
recorder WebSocket, so it fetches the contribution heatmap over plain HTTP
from this small LAN proxy instead of negotiating TLS with GitHub itself.
The proxy reads the calendar through the already-authenticated ``gh`` CLI
(``gh api graphql``); no token is stored, printed or passed to the device.

Record served at ``GET /heatmap.json`` (what ``main/pp_heatmap.c`` parses):

    {"user": "Cheong43", "name": "Zhichang Lin", "start": "2025-12-28",
     "days": [0, 1, 0, ...], "total": 390, "fetched_at": 1764489600}

``days`` holds whole weeks, oldest first, starting on the ``start`` Sunday.
``GET /health`` answers ``{"ok": true}``.

Usage:

    python3 tools/github_heatmap_proxy.py --user Cheong43 --port 8790
    python3 tools/github_heatmap_proxy.py --user Cheong43 --weeks 27 --host 192.168.1.20

Then enter ``http://<this computer's LAN IP>:8790/heatmap.json`` as the
"heatmap proxy URL" on the badge's setup page (http://192.168.4.1).
"""

from __future__ import annotations

import argparse
import datetime as dt
import json
import subprocess
import sys
import threading
import time
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from urllib.parse import parse_qs, urlparse

WEEKS_MAX = 53
CACHE_SECONDS_DEFAULT = 300


def sunday_on_or_before(day: dt.date) -> dt.date:
    return day - dt.timedelta(days=(day.weekday() + 1) % 7)


def graphql_calendar(user: str, start: dt.date, end: dt.date) -> dict:
    """Ask GitHub for the contribution calendar between two dates (UTC)."""
    query = """
query($login: String!, $from: DateTime!, $to: DateTime!) {
  user(login: $login) {
    login
    name
    avatarUrl
    contributionsCollection(from: $from, to: $to) {
      contributionCalendar {
        totalContributions
        weeks { contributionDays { date contributionCount } }
      }
    }
  }
}"""
    variables = {
        "login": user,
        "from": f"{start.isoformat()}T00:00:00Z",
        "to": f"{end.isoformat()}T23:59:59Z",
    }
    result = subprocess.run(
        ["gh", "api", "graphql", "-f", f"query={query}", "-F", f"login={user}",
         "-F", f"from={variables['from']}", "-F", f"to={variables['to']}"],
        check=False, capture_output=True, text=True,
    )
    if result.returncode != 0:
        raise RuntimeError(f"gh api graphql failed: {result.stderr.strip() or result.stdout.strip()}")
    payload = json.loads(result.stdout)
    if payload.get("errors"):
        raise RuntimeError(f"GitHub GraphQL errors: {payload['errors']}")
    data = payload["data"]["user"]
    if not data:
        raise RuntimeError(f"GitHub user {user!r} not found")
    return data


def build_record(user: str, weeks: int) -> dict:
    today = dt.date.today()
    start = sunday_on_or_before(today - dt.timedelta(days=(weeks - 1) * 7))
    end = start + dt.timedelta(days=weeks * 7 - 1)
    data = graphql_calendar(user, start, end)
    counts: dict[str, int] = {}
    calendar = data["contributionsCollection"]["contributionCalendar"]
    for week in calendar["weeks"]:
        for day in week["contributionDays"]:
            counts[day["date"]] = int(day["contributionCount"])
    days: list[int] = []
    for offset in range(weeks * 7):
        day = start + dt.timedelta(days=offset)
        days.append(counts.get(day.isoformat(), 0))
    record = {
        "user": data["login"],
        "name": data.get("name") or data["login"],
        "avatar": data.get("avatarUrl", ""),
        "start": start.isoformat(),
        "days": days,
        "total": sum(days),
        "fetched_at": int(time.time()),
    }
    return record


class ProxyState:
    def __init__(self, user: str, weeks: int, cache_seconds: int) -> None:
        self.user = user
        self.weeks = weeks
        self.cache_seconds = cache_seconds
        self.lock = threading.Lock()
        self.cached: dict | None = None
        self.cached_at = 0.0
        self.last_error = ""

    def record(self) -> dict:
        with self.lock:
            now = time.time()
            if self.cached is not None and now - self.cached_at < self.cache_seconds:
                return self.cached
        try:
            record = build_record(self.user, self.weeks)
        except Exception as error:  # noqa: BLE001 - surfaced to the caller
            self.last_error = str(error)
            raise
        with self.lock:
            self.cached = record
            self.cached_at = time.time()
        return record


def handler_for(state: ProxyState):  # noqa: ANN201 - http.server contract
    class Handler(BaseHTTPRequestHandler):
        server_version = "LinPassportHeatmap/1"

        def _send(self, status: int, body: bytes, content_type: str) -> None:
            self.send_response(status)
            self.send_header("Content-Type", content_type)
            self.send_header("Content-Length", str(len(body)))
            self.send_header("Cache-Control", "no-store")
            self.end_headers()
            self.wfile.write(body)

        def _json(self, status: int, payload: dict) -> None:
            self._send(status, json.dumps(payload, separators=(",", ":")).encode(),
                       "application/json; charset=utf-8")

        def do_GET(self) -> None:  # noqa: N802 - http.server contract
            parsed = urlparse(self.path)
            if parsed.path == "/health":
                self._json(200, {"ok": True})
                return
            if parsed.path != "/heatmap.json":
                self._json(404, {"error": "not found"})
                return
            query = parse_qs(parsed.query)
            user = (query.get("user") or [state.user])[0]
            try:
                weeks = int((query.get("weeks") or [str(state.weeks)])[0])
            except ValueError:
                weeks = state.weeks
            weeks = max(1, min(WEEKS_MAX, weeks))
            try:
                if user != state.user or weeks != state.weeks:
                    payload = build_record(user, weeks)
                else:
                    payload = state.record()
            except Exception as error:  # noqa: BLE001
                print(f"[proxy] {error}", file=sys.stderr)
                self._json(502, {"error": str(error)[:200]})
                return
            self._json(200, payload)

        def log_message(self, fmt: str, *args) -> None:  # noqa: ANN002
            print(f"[proxy] {self.address_string()} {fmt % args}", flush=True)

    return Handler


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    parser.add_argument("--user", default="Cheong43", help="GitHub login (default: Cheong43)")
    parser.add_argument("--weeks", type=int, default=WEEKS_MAX,
                        help=f"whole weeks to serve, 1..{WEEKS_MAX} (default: {WEEKS_MAX})")
    parser.add_argument("--host", default="0.0.0.0",
                        help="interface to listen on; use your LAN IP to stay off other interfaces")
    parser.add_argument("--port", type=int, default=8790)
    parser.add_argument("--cache-seconds", type=int, default=CACHE_SECONDS_DEFAULT,
                        help="reuse a fetched calendar for this long (default: 300)")
    args = parser.parse_args(argv)
    if not 1 <= args.weeks <= WEEKS_MAX:
        parser.error(f"--weeks must be between 1 and {WEEKS_MAX}")

    state = ProxyState(args.user, args.weeks, args.cache_seconds)
    # Warm the cache once so a bad login or missing gh auth fails fast.
    try:
        record = state.record()
    except Exception as error:  # noqa: BLE001
        print(f"error: {error}", file=sys.stderr)
        print("hint: run `gh auth login` or check the GitHub login name.", file=sys.stderr)
        return 1
    print(f"[proxy] serving {record['total']} contributions of @{record['user']} "
          f"from {record['start']} ({len(record['days'])} days)", flush=True)
    server = ThreadingHTTPServer((args.host, args.port), handler_for(state))
    host_shown = args.host if args.host not in ("0.0.0.0", "") else "<LAN IP>"
    print(f"[proxy] http://{host_shown}:{args.port}/heatmap.json  (Ctrl+C to stop)", flush=True)
    try:
        server.serve_forever()
    except KeyboardInterrupt:
        print("\n[proxy] stopped", flush=True)
    return 0


if __name__ == "__main__":
    sys.exit(main())
