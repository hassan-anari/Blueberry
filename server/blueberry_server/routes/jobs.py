"""Jobs: GET /jobs, GET /jobs/{id} (account-level jobs are polled), POST /jobs/{id}/cancel."""
from fastapi import APIRouter, Depends, Query, Request

from .. import jobs
from ..config import limit
from ..deps import current_actor
from ..http import idempotency_key, json_response, page_limit, uuid_param
from ..identity import Actor

router = APIRouter()


@router.get("/jobs")
def list_jobs(workspace_id: str | None = None, brand_id: str | None = None, cursor: str | None = None,
              limit_: int | None = Query(None, alias="limit"), actor: Actor = Depends(current_actor)):
    if workspace_id:
        uuid_param(workspace_id)
    if brand_id:
        uuid_param(brand_id)
    return json_response(jobs.list_(actor, workspace_id, brand_id, cursor, page_limit(limit_)))


@router.get("/jobs/{job_id}")
def get_job(job_id: str, actor: Actor = Depends(current_actor)):
    job = jobs.get(actor, uuid_param(job_id))
    headers = {}
    if job["state"] not in jobs.TERMINAL:
        headers["Retry-After"] = str(max(1, limit("jobs.poll_interval_ms") // 1000))
    return json_response(job, headers=headers)


@router.post("/jobs/{job_id}/cancel")
def cancel_job(job_id: str, request: Request, actor: Actor = Depends(current_actor)):
    return jobs.cancel(actor, uuid_param(job_id), idempotency_key(request))
