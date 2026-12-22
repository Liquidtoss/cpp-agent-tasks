# Environment for the agent and the grader: GCC 13.3, Clang 18.1 and the
# sanitizers on Ubuntu 24.04, the same toolchain the grader was validated with.
FROM ubuntu:24.04
RUN apt-get update \
 && DEBIAN_FRONTEND=noninteractive apt-get install -y --no-install-recommends \
      g++ clang cmake ninja-build gdb python3 git ca-certificates \
 && rm -rf /var/lib/apt/lists/*
WORKDIR /work
