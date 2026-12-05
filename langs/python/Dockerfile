# REGISTRY can point at a mirror; the digest keeps the image identical.
ARG REGISTRY=docker.io
FROM ${REGISTRY}/library/python@sha256:168d3a5d10f2152f8e8d77b6843ac82c22a846cfefeef7afdf9aa630404e82a7
RUN --mount=type=secret,id=ca,required=false \
    if [ -f /run/secrets/ca ]; then export PIP_CERT=/run/secrets/ca; fi; \
    pip install --no-cache-dir ruff==0.17.6
COPY ruff.toml /opt/lr/ruff.toml
WORKDIR /work
