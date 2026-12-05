# REGISTRY can point at a mirror; the digest keeps the image identical.
ARG REGISTRY=docker.io
FROM ${REGISTRY}/library/rust@sha256:8e8cf8f7fd54a2d23d5a743b3a03f56e26b6c774276c33fa0595111704ebb15c
RUN --mount=type=secret,id=ca,required=false \
    if [ -f /run/secrets/ca ]; then export SSL_CERT_FILE=/run/secrets/ca CURL_CA_BUNDLE=/run/secrets/ca; fi; \
    rustup component add clippy
WORKDIR /work
