"""HTTP transport boundary.

``Transport`` is the only place network I/O happens. Tests inject
``mock_provider.MockGraph``; live validation uses ``UrllibTransport``.
"""
from __future__ import annotations

import json
import socket
import urllib.error
import urllib.parse
import urllib.request
from dataclasses import dataclass
from typing import Any, Protocol


@dataclass
class Response:
    status: int
    body: dict[str, Any]
    headers: dict[str, str]


class TransportTimeout(Exception):
    """Request sent (or possibly sent) but no response: outcome is ambiguous."""


class TransportConnectError(Exception):
    """Connection could not be established: request was definitely not delivered."""


class Transport(Protocol):
    def request(self, method: str, url: str, params: dict[str, Any] | None = None,
                headers: dict[str, str] | None = None, timeout: float = 30.0) -> Response: ...


class UrllibTransport:
    """Minimal stdlib transport used only by gated live checks."""

    def request(self, method: str, url: str, params: dict[str, Any] | None = None,
                headers: dict[str, str] | None = None, timeout: float = 30.0) -> Response:
        params = {k: v for k, v in (params or {}).items() if v is not None}
        data = None
        if method == "GET" or method == "DELETE":
            if params:
                url = url + ("&" if "?" in url else "?") + urllib.parse.urlencode(params)
        else:
            data = urllib.parse.urlencode(
                {k: (json.dumps(v) if isinstance(v, (dict, list)) else v) for k, v in params.items()}
            ).encode()
        req = urllib.request.Request(url, data=data, method=method, headers=headers or {})
        try:
            with urllib.request.urlopen(req, timeout=timeout) as r:
                raw = r.read()
                return Response(r.status, _json(raw), dict(r.headers))
        except urllib.error.HTTPError as e:
            return Response(e.code, _json(e.read()), dict(e.headers or {}))
        except (socket.timeout, TimeoutError) as e:
            raise TransportTimeout(str(e)) from e
        except urllib.error.URLError as e:
            if isinstance(e.reason, (socket.timeout, TimeoutError)):
                raise TransportTimeout(str(e)) from e
            raise TransportConnectError(str(e)) from e


def _json(raw: bytes) -> dict[str, Any]:
    try:
        v = json.loads(raw or b"{}")
        return v if isinstance(v, dict) else {"data": v}
    except ValueError:
        return {"error": {"message": "non-JSON response", "code": -1}}
