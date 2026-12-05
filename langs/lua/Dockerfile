# REGISTRY can point at a mirror; the digest keeps the image identical.
ARG REGISTRY=docker.io
FROM ${REGISTRY}/library/ubuntu@sha256:168a88cc61bdd95c8f871e3903d4e0a525e340c2b28a70dadd6d1503ecc7c391
RUN apt-get update -qq && apt-get install -y -qq --no-install-recommends lua5.4=5.4.6-3build2 lua-check=1.1.2-1 && rm -rf /var/lib/apt/lists/*
WORKDIR /work
