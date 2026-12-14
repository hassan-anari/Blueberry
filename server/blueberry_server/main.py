"""ASGI entry point: uvicorn blueberry_server.main:app"""
from .app import create_app
from .jobs import load_handlers

load_handlers()
app = create_app()
