# Blueberry server image (development/test only; no production hosting is selected — O-19).
FROM python:3.12-slim-bookworm@sha256:44cf1793efa7c7a476bb0f2cff81443f4a072c90c1cb127e2924933daa3e8c64
ENV PYTHONDONTWRITEBYTECODE=1 PYTHONUNBUFFERED=1 PIP_DISABLE_PIP_VERSION_CHECK=1
WORKDIR /app
COPY server/requirements.lock /app/server/requirements.lock
RUN pip install --no-cache-dir --require-hashes --only-binary=:all: -r /app/server/requirements.lock
COPY contracts/v1 /app/contracts/v1
COPY server /app/server
WORKDIR /app/server
RUN useradd --system --uid 10001 blueberry
USER blueberry
ENV BLUEBERRY_CONTRACT_DIR=/app/contracts/v1
EXPOSE 8000
CMD ["python", "-m", "blueberry_server.cli", "serve"]
