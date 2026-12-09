"""FastAPI dependencies: the authenticated actor (bearer access token) and parsed JSON bodies."""
from fastapi import Request

from .http import read_json
from .identity import Actor, authenticate


def current_actor(request: Request) -> Actor:
    actor = authenticate(request.headers.get("authorization"))
    request.state.actor = actor
    return actor


async def json_body(request: Request):
    return await read_json(request)
