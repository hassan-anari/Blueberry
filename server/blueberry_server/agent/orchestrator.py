"""Durable Agent orchestrator: the `agent.run` job handler (SPEC §6, AGENT_SESSIONS_AND_MEMORY.md "Execution and
policy"; reuses the Phase 01C turn loop shape: model proposes -> validate -> authorise -> approval gate -> execute).

Execution of one run
1. Claim: under the run row lock rotate the lease token (fencing), count the dispatch, move queued -> running, open
   the assistant output message on the run's branch.
2. Context: built server-side from the authenticated scope (context.build); the model never supplies scope.
3. Turns (bounded: model turns, provider attempts, tool calls per turn = agent.tool_calls_per_turn, run deadline,
   output tokens): each turn streams one provider response. Text deltas are flushed in bounded batches; every flush
   is one fenced transaction that appends the text to the streaming markdown block and the `message.delta` events,
   and observes a durable cancel request. Tool calls are validated and executed by the typed registry (tools.py).
4. Finish: the final blocks, the message, usage and the terminal run event commit in ONE transaction.

Failure semantics
* Fallback to the next admitted candidate only before any visible output and before any tool effect; never two
  providers' text in one answer.
* After visible output, a provider failure ends the run `failed` with the partial text preserved (block `partial`,
  message `partial`) and an `error` block; cancellation keeps the partial text (message `cancelled`).
* Restart (a new dispatch of a `running` run): a tool execution left `started` makes the run `unknown` (effect
  uncertain, never repeated); visible partial output makes it `failed` (interrupted) with the text kept; otherwise
  the run restarts its provider work from the beginning (nothing visible or effectful happened).
* A run dispatched more than MAX_DISPATCHES times fails (crash-loop bound; Agent-side counterpart of QA-F3)."""
from __future__ import annotations

import json
import logging
import time

from .. import db, jobs
from ..config import limit
from ..contract import sha256_of
from ..problems import ApiError, problem, utcnow
from . import context, quota, runs, store, tools
from .core import new_id, tx
from .providers import gateway
from .providers.base import Finish, ModelMessage, ModelRequest, ProviderError, TextDelta, ToolCallRequest, UsageReport
from .providers.config import config_version, limits as provider_limits
from .settings import agent_settings
from .text import estimate_tokens

log = logging.getLogger("blueberry.agent")
MAX_DISPATCHES = 3
DELTA_EVENT_CHARS = 4096
MARKDOWN_MAX_CHARS = 131072


class _Fail(Exception):
    """Ends the run as failed with a sanitised Problem; partial output is preserved."""

    def __init__(self, error: dict):
        self.error = error


class Stop(Exception):
    def __init__(self, kind: str):
        self.kind = kind        # cancelled | fenced | deadline


def on_job_exhausted(conn, job) -> None:
    """The job reaper (Phase 03 R3) finalised this run's job after its last allowed attempt lost its lease, so no
    dispatch will ever recover the run. Close the run in the same transaction with the restart-recovery outcome
    (uncertain tool effect -> unknown; otherwise failed, partial output preserved), never continuing generation."""
    w = Worker(None, str(job["payload"]["run_id"]))
    w.account_id = str(job["account_id"])
    w.finalize_exhausted(conn)


def on_job_cancel(conn, job) -> None:
    """RK-3 (QA-K-F4): a Job Center cancel (POST /jobs/{id}/cancel) of an agent.run job is a cancel of its run.
    Same transaction as the job change, lock order job -> run (as the reaper and the claim).
    * job `cancelled` (it was queued, or a claim found it cancel_requested): no handler will run again, so the run is
      closed here: queued -> cancelled; running/cancel_requested -> cancelled with the partial output kept, the lease
      token rotated (a zombie worker is fenced and cannot publish), interrupted attempts held as unknown usage.
    * job `cancel_requested` (a worker holds the lease): the run gets the durable run cancel request; the worker ends it
      `cancelled` at its next poll or heartbeat (Worker.execute), exactly like POST /agent/runs/{id}/cancel."""
    run_id = str((job["payload"] or {}).get("run_id") or "")
    if not run_id:
        return
    run = db.one(conn, "SELECT * FROM agent_runs WHERE id=:r FOR UPDATE", r=run_id)
    if run is None or run["state"] in runs.TERMINAL or run["state"] in ("unknown", "waiting_approval"):
        return
    if run["state"] == "queued":
        finish_cancelled_queued(conn, run)
        return
    if run["state"] == "running":
        runs.set_state(conn, run_id, "cancel_requested", cancel_requested_at=utcnow())
    if job["state"] == "cancelled":
        w = Worker(None, run_id)
        w.account_id = str(job["account_id"])
        w.finalize_exhausted(conn)          # run is cancel_requested here -> cancelled, partial kept, fenced


@jobs.handler("agent.run", on_exhausted=on_job_exhausted, on_cancel=on_job_cancel)
def handle(ctx: jobs.JobContext, job) -> dict | None:
    Worker(ctx, str(job["payload"]["run_id"])).execute()
    # A Job Center cancel that arrived while this dispatch held the lease must end the job `cancelled`, not
    # `succeeded`: the heartbeat raises jobs.Cancelled for run_once to record (lease loss is handled there too).
    ctx.heartbeat()
    return None


def finish_cancelled_queued(conn, row) -> None:
    """queued -> cancelled under the caller's lock; the token is cleared so a racing claim cannot continue it."""
    db.exec_(conn, "UPDATE agent_runs SET lease_token=NULL WHERE id=:r", r=row["id"])
    runs.set_state(conn, row["id"], "cancelled", event="run.cancelled", partial=False)


def _durable_attempts(conn, run_id: str) -> int:
    return int(db.one(conn, "SELECT coalesce(max(attempt_no), 0) AS n FROM agent_provider_attempts WHERE run_id=:r",
                      r=run_id)["n"])


def _hold_interrupted(conn, run_id: str) -> None:
    """Attempts left `started` by a dead dispatch become `interrupted`; their reservations are settled as unknown usage
    (held_unknown: still counted, never zero) because the provider may have generated tokens."""
    rows = db.all_(conn, "SELECT id FROM agent_provider_attempts WHERE run_id=:r AND state='started'", r=run_id)
    if not rows:
        return
    db.exec_(conn, "UPDATE agent_provider_attempts SET state='interrupted', cost_state='unknown', finished_at=:n "
                   "WHERE run_id=:r AND state='started'", n=utcnow(), r=run_id)
    for res in db.all_(conn, """SELECT id FROM agent_usage_reservations WHERE run_id=:r AND state='reserved'
                                AND attempt_id::text = ANY(:a)""", r=run_id, a=[str(x["id"]) for x in rows]):
        quota.settle(conn, str(res["id"]), None)


class Worker:
    def __init__(self, ctx: jobs.JobContext | None, run_id: str):
        self.ctx, self.run_id = ctx, run_id
        self.token = new_id()
        self.account_id = ctx.account_id if ctx else None
        self.visible = False          # any model text flushed in this run
        self.effects = False          # any tool effect (internal) committed in this run
        self.ordinal = 0
        self.block = None             # current streaming markdown block {"id","ordinal","text"}
        self.buffer = ""
        self.last_flush = time.monotonic()
        self.last_beat = time.monotonic()
        self.last_cancel_check = 0.0
        self.cancel_seen = False
        self.usage: list[UsageReport] = []
        self.tool_calls = 0
        self.attempts = 0

    # ------------------------------------------------------------------ claim / recovery
    def execute(self) -> None:
        if self.account_id is None:
            self.account_id = self._account_of_run()
            if self.account_id is None:
                return
        claimed = self._claim()
        if claimed is None:
            return
        try:
            self._run()
        except runs.Fenced:
            log.info("agent run %s: fenced (lease lost or deleted)", self.run_id)
        except Stop as s:
            if s.kind == "fenced":
                return
            self._finish("cancelled" if s.kind == "cancelled" else "failed",
                         error=None if s.kind == "cancelled" else problem("provider_error", None,
                                                                          "provider_error class=timeout effect=none"))
        except _Fail as f:
            try:
                self._flush(force=True, check_cancel=False)
                self._finish("failed", f.error)
            except (runs.Fenced, Stop):
                pass
        except jobs.Cancelled as c:
            if str(c) != "cancel requested":
                log.info("agent run %s: job lease lost", self.run_id)
                return
            # RK-3: the job was cancelled through the Job Center while this dispatch streamed: end the run cancelled
            # (partial kept) under the run fence, then let run_once record the job cancelled.
            try:
                self._flush(force=True, check_cancel=False)
                self._finish("cancelled", None)
            except (runs.Fenced, Stop):
                pass
            raise
        except Exception as exc:  # noqa: BLE001 - sanitised; the partial output is preserved
            log.warning("agent run %s failed: %s", self.run_id, type(exc).__name__)
            try:
                self._flush(force=True, check_cancel=False)
                self._finish("failed", error=problem("internal_error"))
            except (runs.Fenced, Stop):
                pass

    def _account_of_run(self):
        with db.system() as conn:
            r = db.one(conn, "SELECT account_id FROM jobs WHERE kind='agent.run' AND payload->>'run_id' = :r LIMIT 1",
                       r=self.run_id)
        return str(r["account_id"]) if r else None

    def _claim(self):
        with tx(self.account_id) as conn:
            run = db.one(conn, "SELECT * FROM agent_runs WHERE id=:r FOR UPDATE", r=self.run_id)
            if run is None or run["state"] in runs.TERMINAL or run["state"] in ("unknown", "waiting_approval"):
                return None
            db.exec_(conn, "UPDATE agent_runs SET lease_token=:t, dispatch_count=dispatch_count+1 WHERE id=:r",
                     t=self.token, r=self.run_id)
            run = db.one(conn, "SELECT * FROM agent_runs WHERE id=:r", r=self.run_id)
            self.run = run
            self.attempts = _durable_attempts(conn, self.run_id)
            self.conv = db.one(conn, "SELECT * FROM agent_conversations WHERE id=:c", c=run["conversation_id"])
            if run["dispatch_count"] > MAX_DISPATCHES:
                self._finish_in(conn, "failed", problem("internal_error", None, "run dispatched too many times"))
                return None
            if run["state"] == "cancel_requested":
                self._load_output(conn)
                self._finish_in(conn, "cancelled", None)
                return None
            if run["state"] == "queued":
                runs.set_state(conn, self.run_id, "running", token=self.token, event="run.started")
                self._open_output(conn)
                return run
            # state == running: a previous dispatch died (restart recovery)
            self._load_output(conn)
            _hold_interrupted(conn, self.run_id)
            uncertain = db.all_(conn, "SELECT id FROM agent_tool_executions WHERE run_id=:r AND status='started'",
                                r=self.run_id)
            if uncertain:
                db.exec_(conn, "UPDATE agent_tool_executions SET status='unknown', reason='worker_lost', finished_at=:n "
                               "WHERE run_id=:r AND status='started'", n=utcnow(), r=self.run_id)
                self._finish_in(conn, "unknown", problem("service_unavailable", None,
                                                         "tool effect outcome unknown; reconciliation required"))
                return None
            has_output = db.one(conn, """SELECT 1 AS x FROM agent_blocks WHERE message_id=:m AND
                    (kind <> 'markdown' OR length(payload->>'text') > 0)""", m=self.run["output_message_id"])
            committed_tools = db.one(conn, "SELECT 1 AS x FROM agent_tool_executions WHERE run_id=:r AND "
                                           "status='succeeded' AND side_effect <> 'none'", r=self.run_id)
            if has_output or committed_tools:
                self._finish_in(conn, "failed", problem("service_unavailable", None,
                                                        "generation interrupted; partial output preserved"))
                return None
            return run

    def finalize_exhausted(self, conn) -> None:
        """See on_job_exhausted. Takes the fence (lease_token) so a zombie dispatch can no longer write."""
        run = db.one(conn, "SELECT * FROM agent_runs WHERE id=:r FOR UPDATE", r=self.run_id)
        if run is None or run["state"] in runs.TERMINAL or run["state"] in ("unknown", "waiting_approval"):
            return
        db.exec_(conn, "UPDATE agent_runs SET lease_token=:t WHERE id=:r", t=self.token, r=self.run_id)
        self.run = db.one(conn, "SELECT * FROM agent_runs WHERE id=:r", r=self.run_id)
        self.conv = db.one(conn, "SELECT * FROM agent_conversations WHERE id=:c", c=self.run["conversation_id"])
        if self.run["output_message_id"] is not None:
            self._load_output(conn)
        if run["state"] == "cancel_requested":
            self._finish_in(conn, "cancelled", None)
            return
        _hold_interrupted(conn, self.run_id)
        if db.one(conn, "SELECT 1 AS x FROM agent_tool_executions WHERE run_id=:r AND status='started'", r=self.run_id):
            db.exec_(conn, "UPDATE agent_tool_executions SET status='unknown', reason='worker_lost', finished_at=:n "
                           "WHERE run_id=:r AND status='started'", n=utcnow(), r=self.run_id)
            self._finish_in(conn, "unknown", problem("service_unavailable", None,
                                                     "tool effect outcome unknown; reconciliation required"))
            return
        self._finish_in(conn, "failed", problem("service_unavailable", None,
                                                "generation interrupted; dispatch attempts exhausted"))

    def _open_output(self, conn) -> None:
        inp = db.one(conn, "SELECT * FROM agent_messages WHERE id=:m", m=self.run["input_message_id"])
        msg = store._insert_message(conn, self.conv, str(self.run["branch_id"]), inp, "assistant", "streaming",
                                    run_id=self.run_id)
        db.exec_(conn, "UPDATE agent_branches SET head_message_id=:m WHERE id=:b", m=msg["id"], b=self.run["branch_id"])
        db.exec_(conn, "UPDATE agent_runs SET output_message_id=:m WHERE id=:r", m=msg["id"], r=self.run_id)
        self.output_id = str(msg["id"])
        self.run = db.one(conn, "SELECT * FROM agent_runs WHERE id=:r", r=self.run_id)

    def _load_output(self, conn) -> None:
        self.output_id = str(self.run["output_message_id"]) if self.run["output_message_id"] else None
        if self.output_id:
            last = db.one(conn, "SELECT max(ordinal) AS o FROM agent_blocks WHERE message_id=:m", m=self.output_id)
            self.ordinal = (int(last["o"]) + 1) if last and last["o"] is not None else 0
            blk = db.one(conn, """SELECT * FROM agent_blocks WHERE message_id=:m AND kind='markdown' AND state='streaming'
                                  ORDER BY ordinal DESC LIMIT 1""", m=self.output_id)
            if blk is not None:
                self.block = {"id": str(blk["block_id"]), "ordinal": int(blk["ordinal"]),
                              "text": blk["payload"].get("text", "")}

    # ------------------------------------------------------------------ main loop
    def _run(self) -> None:
        lim = provider_limits()
        with tx(self.account_id) as conn:
            self._step(conn, "Preparing context", "running")
            try:
                built = context.build(conn, self.run, self.conv)
            except ApiError as e:
                raise _Fail(problem(e.code, None, e.detail))
            from . import local_actions
            msg_ctx = local_actions.message_context(conn, self.run)
            self._step(conn, "Preparing context", "done")
        messages: list[ModelMessage] = built.messages
        tool_defs = tools.model_schemas(self.run["agent_mode"], msg_ctx)
        for turn in range(int(lim["model_turns_per_run"])):
            req = ModelRequest(task="chat" if not tool_defs else "tool_workflow", messages=messages,
                               tools=tool_defs if turn < int(lim["model_turns_per_run"]) - 1 else [],
                               images=built.images, max_output_tokens=int(lim["max_output_tokens"]),
                               data_class=built.data_class, idempotency_key=f"{self.run_id}:{turn}")
            calls, text = self._turn(req)
            if not calls:
                self._flush(force=True)
                self._finish("completed", None)
                return
            self._close_markdown()
            messages = messages + [ModelMessage("assistant", text, tool_calls=[
                {"id": c.id, "name": c.name, "arguments": c.arguments if isinstance(c.arguments, dict) else {}}
                for c in calls])]
            per_turn = limit("agent.tool_calls_per_turn")
            for i, call in enumerate(calls):
                self.last_cancel_check = 0.0
                if self._cancelled():
                    raise Stop("cancelled")      # a durable cancel prevents every not-yet-started action
                if i >= per_turn or self.tool_calls >= per_turn * int(lim["model_turns_per_run"]):
                    result = tools.reject(self, call, "tool_call_limit")
                else:
                    self.tool_calls += 1
                    result = tools.dispatch(self, call)
                messages.append(ModelMessage("tool", result, tool_call_id=call.id))
            built.images = []         # images are sent with the first turn only
        self._flush(force=True)
        self._finish("completed", None)

    def _turn(self, req: ModelRequest):
        lim = provider_limits()
        with tx(self.account_id) as conn:
            cands, rejected = gateway.plan(conn, self.run["route_mode"], req)
        if not cands:
            log.info("agent run %s: no admitted candidate (%s)", self.run_id, ",".join(sorted(set(rejected.values()))))
            raise _Fail(problem("capability_unavailable", None,
                                "no admitted model for this request: " + ",".join(sorted(set(rejected.values())))))
        last_err: ProviderError | None = None
        for cand in cands:
            if self.attempts >= int(lim["provider_attempts_per_run"]):
                if last_err is None:      # the run's durable attempt budget was used by earlier dispatches
                    raise _Fail(problem("provider_error", None, "provider_error class=unavailable effect=none "
                                                                "(provider attempts per run exhausted)"))
                break
            if self.visible or self.effects:
                if last_err is not None:
                    break          # never fall back after visible output or an effect
            with tx(self.account_id) as conn:
                if gateway.is_killed(conn, cand):
                    continue
            try:
                return self._attempt(cand, req)
            except ProviderError as e:
                last_err = e
                if self.visible or self.effects or e.effect != "none":
                    break
                continue
        if last_err is None:
            raise _Fail(problem("capability_unavailable", None, "no admitted model available"))
        cls = last_err.cls
        code = "rate_limited" if cls == "rate_limited" else "provider_error"
        raise _Fail(problem(code, None, f"provider_error class={cls} effect={last_err.effect}",
                            retry_after_s=last_err.retry_after_s))

    def _attempt(self, cand, req: ModelRequest):
        attempt_id = new_id()
        est_in = estimate_tokens("".join(m.content for m in req.messages))
        with tx(self.account_id) as conn:
            self._fence(conn)
            # RK-1 (QA-K-F1): the attempt number comes from durable state under the run row lock (taken by _fence),
            # never from a per-process counter, so a restarted or taken-over dispatch records a new attempt.
            self.attempts = _durable_attempts(conn, self.run_id) + 1
            if self.attempts > int(provider_limits()["provider_attempts_per_run"]):
                raise _Fail(problem("provider_error", None, "provider_error class=unavailable effect=none "
                                                            "(provider attempts per run exhausted)"))
            reservation = quota.reserve(conn, self.account_id, "agent_tokens_monthly", est_in + req.max_output_tokens,
                                        run_id=self.run_id, attempt_id=attempt_id)
            db.exec_(conn, """INSERT INTO agent_provider_attempts (id, run_id, conversation_id, attempt_no, provider_id,
                                  model, route_id, config_version, state, started_at, account_id, tenant_id,
                                  workspace_id, brand_id)
                              VALUES (:i, :r, :c, :n, :p, :m, :ro, :cv, 'started', :t, :a, :te, :w, :b)""",
                     i=attempt_id, r=self.run_id, c=self.run["conversation_id"], n=self.attempts, p=cand.provider_id,
                     m=cand.model, ro=f"{self.run['route_mode']}:{cand.route_key}", cv=config_version(), t=utcnow(),
                     a=self.account_id, te=self.run["tenant_id"], w=self.run["workspace_id"], b=self.run["brand_id"])
            db.exec_(conn, "UPDATE agent_runs SET route_id=:ro, config_version=:cv, provider_attempts=:n WHERE id=:r",
                     ro=f"{self.run['route_mode']}:{cand.route_key}", cv=config_version(), n=self.attempts, r=self.run_id)
            self._step(conn, "Generating", "running")
        started = time.monotonic()
        ttft = None
        calls: list[ToolCallRequest] = []
        text = ""
        usage = None
        finish = "stop"
        visible_before = self.visible
        try:
            for ev in gateway.adapter(cand).stream(req, self._cancelled):
                if isinstance(ev, TextDelta):
                    if ttft is None:
                        ttft = int((time.monotonic() - started) * 1000)
                    text += ev.text
                    self._delta(ev.text)
                elif isinstance(ev, ToolCallRequest):
                    calls.append(ev)
                elif isinstance(ev, UsageReport):
                    usage = ev
                elif isinstance(ev, Finish):
                    finish = ev.reason
                self._tick()
            if finish == "cancelled":
                raise Stop("cancelled")
            self._flush(force=True)
        except ProviderError as e:
            self._flush(force=True, check_cancel=False)
            self._end_attempt(attempt_id, reservation, "failed", e.cls, None, usage, started, ttft,
                              visible=self.visible and not visible_before)
            raise
        except BaseException:
            self._flush(force=True, check_cancel=False)
            self._end_attempt(attempt_id, reservation, "failed", "cancelled", None, usage, started, ttft,
                              visible=self.visible and not visible_before)
            raise
        self._end_attempt(attempt_id, reservation, "succeeded", None, finish, usage, started, ttft,
                          visible=self.visible and not visible_before)
        return calls, text

    def _end_attempt(self, attempt_id, reservation, state, err_cls, finish, usage, started, ttft, *, visible) -> None:
        u = usage or UsageReport(None, None, False, None, "unknown")
        if state == "succeeded" or usage is not None:
            self.usage.append(u)
        try:
            with tx(self.account_id) as conn:
                db.exec_(conn, """UPDATE agent_provider_attempts SET state=:s, error_class=:e, finish_reason=:f,
                                      visible_output=:v, latency_ms=:l, ttft_ms=:tt, input_tokens=:i, output_tokens=:o,
                                      measured=:m, cost_micro_usd=:c, cost_state=:cs, upstream_provider=:up,
                                      finished_at=:n WHERE id=:id""",
                         s=state, e=err_cls, f=finish, v=visible, l=int((time.monotonic() - started) * 1000), tt=ttft,
                         i=u.input_tokens, o=u.output_tokens, m=u.measured, c=u.cost_micro_usd, cs=u.cost_state,
                         up=u.upstream_provider, n=utcnow(), id=attempt_id)
                if u.input_tokens is not None and u.output_tokens is not None:
                    quota.settle(conn, reservation, int(u.input_tokens) + int(u.output_tokens))
                elif state == "failed" and err_cls in ("rate_limited", "unavailable", "content_policy") and not visible:
                    quota.release(conn, reservation)        # refused before generation: nothing consumed
                else:
                    quota.settle(conn, reservation, None)   # unknown usage: reservation held, never zero
        except Exception:  # noqa: BLE001 - accounting failures are logged, the run outcome stands
            log.warning("agent run %s: attempt accounting failed", self.run_id)

    # ------------------------------------------------------------------ streaming
    def _delta(self, text: str) -> None:
        if self.block is not None and len(self.block["text"]) + len(self.buffer) + len(text) > MARKDOWN_MAX_CHARS:
            raise ProviderError("invalid_output", effect="partial_output", note="markdown block bound")
        self.buffer += text
        self._flush()

    def _tick(self) -> None:
        now = time.monotonic()
        if self.ctx is not None and now - self.last_beat > 5:
            self.ctx.heartbeat()
            self.last_beat = now
        if utcnow() > self.run["deadline_at"]:
            raise Stop("deadline")

    def _cancelled(self) -> bool:
        if self.cancel_seen:
            return True
        now = time.monotonic()
        if now - self.last_cancel_check >= 0.25:
            self.last_cancel_check = now
            self._tick()
            with tx(self.account_id) as conn:
                r = db.one(conn, "SELECT state, lease_token FROM agent_runs WHERE id=:r", r=self.run_id)
            if r is None or r["lease_token"] != self.token:
                raise Stop("fenced")
            self.cancel_seen = r["state"] == "cancel_requested"
        return self.cancel_seen

    def _flush(self, force: bool = False, check_cancel: bool = True) -> None:
        s = agent_settings()
        if not self.buffer:
            if force and check_cancel:
                self._cancelled()
            return
        due = force or len(self.buffer.encode("utf-8")) >= s.worker_flush_bytes or \
            (time.monotonic() - self.last_flush) * 1000 >= s.worker_flush_ms
        if not due:
            return
        with tx(self.account_id) as conn:
            st = self._fence(conn)
            if self.block is None:
                bid = new_id()
                store.insert_block(conn, self.conv, self.output_id, self.ordinal, "markdown",
                                   {"text": "", "direction": "auto"}, state="streaming", block_id=bid)
                self.block = {"id": bid, "ordinal": self.ordinal, "text": ""}
                self.ordinal += 1
                runs.append(conn, self.run_id, "block.started", {"message_id": self.output_id, "block_id": bid,
                                                                  "ordinal": self.block["ordinal"], "kind": "markdown"},
                            token=self.token)
            pending = self.buffer
            offset = len(self.block["text"].encode("utf-8"))
            new_text = self.block["text"] + pending
            db.exec_(conn, "UPDATE agent_blocks SET payload=CAST(:p AS jsonb), fallback_text=:f WHERE block_id=:b",
                     p=json.dumps({"text": new_text, "direction": "auto"}, ensure_ascii=False), f=new_text[:2000],
                     b=self.block["id"])
            for i in range(0, len(pending), DELTA_EVENT_CHARS):
                piece = pending[i:i + DELTA_EVENT_CHARS]
                runs.append(conn, self.run_id, "message.delta", {"message_id": self.output_id,
                                                                  "block_id": self.block["id"], "byte_offset": offset,
                                                                  "text": piece}, token=self.token)
                offset += len(piece.encode("utf-8"))
        self.block["text"] = new_text
        self.buffer = ""
        self.visible = True
        self.last_flush = time.monotonic()
        if st == "cancel_requested":
            self.cancel_seen = True
        if check_cancel and self.cancel_seen:
            raise Stop("cancelled")

    def _fence(self, conn) -> str:
        r = db.one(conn, "SELECT state, lease_token FROM agent_runs WHERE id=:r FOR UPDATE", r=self.run_id)
        if r is None or r["lease_token"] != self.token:
            raise runs.Fenced(self.run_id)
        return r["state"]

    def _close_markdown(self) -> None:
        """Completes the current markdown block (before tool blocks follow it)."""
        if self.block is None:
            return
        with tx(self.account_id) as conn:
            self._fence(conn)
            self._complete_block(conn, self.block)
        self.block = None

    def _complete_block(self, conn, blk, state: str = "complete") -> None:
        payload = {"text": blk["text"], "direction": "auto"}
        sha = sha256_of(payload)
        db.exec_(conn, "UPDATE agent_blocks SET state=:s, sha256=:h, payload=CAST(:p AS jsonb) WHERE block_id=:b",
                 s=state, h=sha, p=json.dumps(payload, ensure_ascii=False), b=blk["id"])
        if state == "complete":
            runs.append(conn, self.run_id, "block.completed", {"message_id": self.output_id, "block_id": blk["id"],
                                                                "revision": 1, "sha256": sha}, token=self.token)
        else:
            row = db.one(conn, "SELECT * FROM agent_blocks WHERE block_id=:b", b=blk["id"])
            runs.append(conn, self.run_id, "block.snapshot", {"message_id": self.output_id,
                                                               "block": store.block_json(row)}, token=self.token)

    # typed (non-streamed) blocks are published atomically once validated
    def add_block(self, conn, kind: str, payload: dict, fallback_text: str, *, required: bool = False,
                  state: str = "complete") -> dict:
        self._fence(conn)
        row = store.insert_block(conn, self.conv, self.output_id, self.ordinal, kind, payload, state=state,
                                 required=required, fallback_text=fallback_text)
        self.ordinal += 1
        runs.append(conn, self.run_id, "block.snapshot", {"message_id": self.output_id, "block": store.block_json(row)},
                    token=self.token)
        return row

    def _step(self, conn, label: str, status: str) -> None:
        row = db.one(conn, "SELECT id FROM agent_steps WHERE run_id=:r AND label=:l", r=self.run_id, l=label)
        now = utcnow()
        if row is None:
            n = db.one(conn, "SELECT count(*) AS n FROM agent_steps WHERE run_id=:r", r=self.run_id)["n"]
            sid = new_id()
            db.exec_(conn, """INSERT INTO agent_steps (id, run_id, conversation_id, ordinal, label, status, created_at,
                                  updated_at, account_id, tenant_id, workspace_id, brand_id)
                              VALUES (:i, :r, :c, :o, :l, :s, :n, :n, :a, :t, :w, :b)""",
                     i=sid, r=self.run_id, c=self.run["conversation_id"], o=int(n), l=label, s=status, n=now,
                     a=self.account_id, t=self.run["tenant_id"], w=self.run["workspace_id"], b=self.run["brand_id"])
        else:
            sid = str(row["id"])
            db.exec_(conn, "UPDATE agent_steps SET status=:s, updated_at=:n WHERE id=:i", s=status, n=now, i=sid)
        runs.append(conn, self.run_id, "step.updated", {"step_id": sid, "label": label, "status": status},
                    token=self.token)

    # ------------------------------------------------------------------ finish
    def _usage_json(self) -> dict | None:
        if not self.usage:
            return None
        ins = [u.input_tokens for u in self.usage]
        outs = [u.output_tokens for u in self.usage]
        costs = [u.cost_micro_usd for u in self.usage]
        states = {u.cost_state for u in self.usage}
        cost_state = "unknown" if "unknown" in states or None in costs else (
            "estimated" if "estimated" in states else ("measured" if "measured" in states else "zero"))
        return {"input_tokens": None if None in ins else sum(ins), "output_tokens": None if None in outs else sum(outs),
                "measured": all(u.measured for u in self.usage),
                "cost_micro_usd": None if cost_state == "unknown" else sum(c or 0 for c in costs),
                "cost_state": cost_state}

    def _finish(self, outcome: str, error: dict | None) -> None:
        with tx(self.account_id) as conn:
            self._fence(conn)
            self._finish_in(conn, outcome, error)

    def _finish_in(self, conn, outcome: str, error: dict | None) -> None:
        """Final blocks + message + usage + terminal event, one transaction (SPEC §6 Streaming)."""
        out_id = getattr(self, "output_id", None)
        has_text = bool(self.block and self.block["text"])
        if self.block is not None:
            if outcome == "completed":
                self._complete_block(conn, self.block)
            elif has_text:
                self._complete_block(conn, self.block, "partial")
            else:
                db.exec_(conn, "UPDATE agent_blocks SET state='error' WHERE block_id=:b", b=self.block["id"])
                runs.append(conn, self.run_id, "block.failed", {"message_id": out_id, "block_id": self.block["id"],
                                                                 "error": error or problem("internal_error")},
                            token=self.token)
            self.block = None
        partial = False
        if out_id:
            any_output = db.one(conn, """SELECT 1 AS x FROM agent_blocks WHERE message_id=:m AND state IN
                                         ('complete','partial') AND kind <> 'error'""", m=out_id) is not None
            partial = any_output and outcome != "completed"
            if error is not None and outcome in ("failed", "unknown"):
                row = store.insert_block(conn, self.conv, out_id, self._next_ordinal(conn, out_id), "error",
                                         {"problem": error}, required=False,
                                         fallback_text=error.get("detail", error["code"])[:2000])
                runs.append(conn, self.run_id, "block.snapshot", {"message_id": out_id, "block": store.block_json(row)},
                            token=self.token)
            status = {"completed": "completed", "cancelled": "cancelled",
                      "failed": "partial" if partial else "failed", "unknown": "partial" if partial else "failed"}[outcome]
            db.exec_(conn, "UPDATE agent_messages SET status=:s, updated_at=:n WHERE id=:m", s=status, n=utcnow(),
                     m=out_id)
            for b in db.all_(conn, "SELECT block_id FROM agent_blocks WHERE message_id=:m AND state IN ('pending','streaming')",
                             m=out_id):
                db.exec_(conn, "UPDATE agent_blocks SET state='partial' WHERE block_id=:b", b=b["block_id"])
            msg = db.one(conn, "SELECT * FROM agent_messages WHERE id=:m", m=out_id)
            text = " ".join((b["payload"].get("text") or "") for b in db.all_(
                conn, "SELECT payload FROM agent_blocks WHERE message_id=:m AND kind='markdown'", m=out_id))
            from .text import normalize_for_match
            db.exec_(conn, "UPDATE agent_messages SET search_text=:s WHERE id=:m", s=normalize_for_match(text)[:8000],
                     m=out_id)
            runs.append(conn, self.run_id, "message.snapshot", {"message": store.message_json(conn, msg)},
                        token=self.token)
        usage = self._usage_json()
        if usage is not None:
            runs.append(conn, self.run_id, "usage.updated", {"usage": usage}, token=self.token)
        event = {"completed": "run.completed", "failed": "run.failed", "cancelled": "run.cancelled",
                 "unknown": "run.status"}[outcome]
        cur = db.one(conn, "SELECT state FROM agent_runs WHERE id=:r", r=self.run_id)
        target = outcome
        if cur["state"] == "queued" and outcome != "cancelled":
            runs.set_state(conn, self.run_id, "running", token=self.token, event=None)
        runs.set_state(conn, self.run_id, target, token=self.token, event=event, partial=partial, usage=usage,
                       error=error if outcome in ("failed", "unknown") else None)
        db.exec_(conn, "UPDATE agent_runs SET lease_token=NULL WHERE id=:r", r=self.run_id)

    def _next_ordinal(self, conn, out_id) -> int:
        last = db.one(conn, "SELECT max(ordinal) AS o FROM agent_blocks WHERE message_id=:m", m=out_id)
        self.ordinal = (int(last["o"]) + 1) if last and last["o"] is not None else 0
        return self.ordinal
