"""FastAPI application factory for the Blueberry /api/v1 surface (Phase 03 subset)."""
from __future__ import annotations

import logging
import os

from fastapi import FastAPI, Request
from fastapi.exceptions import RequestValidationError
from fastapi.responses import JSONResponse
from starlette.exceptions import HTTPException as StarletteHTTPException

from .problems import ApiError, new_trace_id, problem

log = logging.getLogger("blueberry")

PROBLEM_JSON = "application/problem+json"


def _problem_response(body: dict, headers: dict | None = None) -> JSONResponse:
    h = dict(headers or {})
    if body.get("retry_after_s") is not None:
        h["Retry-After"] = str(body["retry_after_s"])
    return JSONResponse(body, status_code=body["status"], headers=h, media_type=PROBLEM_JSON)


def create_app() -> FastAPI:
    from .routes import account, auth, entities, events, future, jobs, meta, objects, sync, tenancy

    app = FastAPI(title="Blueberry API", version="1.0.0", openapi_url=None, docs_url=None, redoc_url=None)

    @app.middleware("http")
    async def trace(request: Request, call_next):
        request.state.trace_id = new_trace_id()
        response = await call_next(request)
        response.headers["X-Trace-Id"] = request.state.trace_id
        response.headers.setdefault("Cache-Control", "no-store")
        return response

    @app.exception_handler(ApiError)
    async def api_error(request: Request, exc: ApiError):
        return _problem_response(exc.body(getattr(request.state, "trace_id", new_trace_id())), exc.headers)

    @app.exception_handler(RequestValidationError)
    async def bad_params(request: Request, exc: RequestValidationError):
        # Path/query/header parameters (bodies are validated with the writer schemas, not by FastAPI).
        return _problem_response(problem("invalid_request", getattr(request.state, "trace_id", None)))

    @app.exception_handler(StarletteHTTPException)
    async def http_error(request: Request, exc: StarletteHTTPException):
        code = {404: "not_found", 405: "invalid_request", 413: "payload_too_large"}.get(exc.status_code, "invalid_request")
        return _problem_response(problem(code, getattr(request.state, "trace_id", None)))

    @app.exception_handler(Exception)
    async def internal(request: Request, exc: Exception):
        tid = getattr(request.state, "trace_id", new_trace_id())
        log.error("internal error trace_id=%s type=%s", tid, type(exc).__name__,
                  exc_info=os.environ.get("BLUEBERRY_LOG_TRACEBACKS") == "1")   # tests only; never in Problems
        return _problem_response(problem("internal_error", tid))

    @app.get("/healthz", include_in_schema=False)
    def healthz():
        return {"status": "ok"}

    from .agent import routes as agent_routes
    for module in (meta, auth, tenancy, entities, sync, jobs, events, objects, account, agent_routes, future):
        app.include_router(module.router, prefix="/api/v1")
    return app
