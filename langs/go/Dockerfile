# REGISTRY can point at a mirror; the digest keeps the image identical.
ARG REGISTRY=docker.io
FROM ${REGISTRY}/library/golang@sha256:d2d2bc1c84f7e60d7d2438a3836ae7d0c847f4888464e7ec9ba3a1339a1ee804
ENV GOFLAGS=-mod=mod GOPROXY=off GOTOOLCHAIN=local GOCACHE=/tmp/gocache
WORKDIR /work
