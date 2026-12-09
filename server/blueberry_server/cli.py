"""Operator CLI: python -m blueberry_server.cli <command>

  migrate            alembic upgrade head (owner role, BLUEBERRY_MIGRATION_DATABASE_URL)
  invite EMAIL       issue a single-use, email-bound invite; prints the code once
  ensure-bucket      create the private bucket if missing
  worker             DB-lease job worker loop (alternative to the Celery worker)
  relay              outbox relay loop
  sweep              one retention sweep
  serve              uvicorn on 0.0.0.0:8000
  agent-provider status|disable|enable TARGET [REASON]
                     Phase 04 provider kill switch (operator only; owner role via BLUEBERRY_MIGRATION_DATABASE_URL).
                     TARGET is a provider id (mock, openrouter) or provider/model. Prints redacted state only.
"""
import pathlib
import sys
import time


def main(argv=None):
    argv = argv or sys.argv[1:]
    cmd = argv[0] if argv else "help"
    if cmd == "migrate":
        from alembic import command
        from alembic.config import Config
        cfg = Config(str(pathlib.Path(__file__).resolve().parents[1] / "alembic.ini"))
        cfg.set_main_option("script_location", str(pathlib.Path(__file__).resolve().parents[1] / "migrations"))
        command.upgrade(cfg, "head")
    elif cmd == "invite":
        from .identity import create_invite
        print(create_invite(argv[1]))
    elif cmd == "ensure-bucket":
        from .objects import ensure_bucket
        ensure_bucket()
    elif cmd == "worker":
        from . import jobs
        jobs.load_handlers()
        jobs.worker_loop()
    elif cmd == "relay":
        from .relay import relay_once
        while True:
            if relay_once() == 0:
                time.sleep(1)
    elif cmd == "sweep":
        from . import jobs
        from .lifecycle import sweep
        jobs.load_handlers()
        print(sweep())
    elif cmd == "agent-provider":
        from .agent.ops import provider_command
        print(provider_command(argv[1:]))
    elif cmd == "serve":
        import uvicorn
        uvicorn.run("blueberry_server.main:app", host="0.0.0.0", port=8000, proxy_headers=True)
    else:
        print(__doc__)


if __name__ == "__main__":
    main()
