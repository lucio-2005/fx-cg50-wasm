#!/usr/bin/env bash
# Builds the module with Docker: ./build.sh
# Any options are for make, such as: ./build.sh clean
set -euo pipefail
cd "$(dirname "$0")"

# The toolchain, from https://github.com/lucio-2005/fxsdk-cg50. The sha256
# always selects this exact image. To update it, copy the name from the notes of
# a release there.
image=ghcr.io/lucio-2005/fxsdk-cg50:0.0.0@sha256:8371d985ab829fa0f3e65c7cd02a7b6863dc669f71d5da56a93e637746e94be9

docker run --rm --user "$(id -u):$(id -g)" -e HOME=/tmp -v "$PWD:/src" \
    "$image" make "$@"
