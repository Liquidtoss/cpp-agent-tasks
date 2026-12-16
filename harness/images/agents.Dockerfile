# The task environment plus the coding-agent CLIs.
# Built by the harness: docker build --build-arg BASE=<task image> ...
ARG BASE
FROM ${BASE}
ARG NODE_VERSION=22.12.0
RUN apt-get update \
 && DEBIAN_FRONTEND=noninteractive apt-get install -y --no-install-recommends curl xz-utils \
 && rm -rf /var/lib/apt/lists/* \
 && curl -fsSL "https://nodejs.org/dist/v${NODE_VERSION}/node-v${NODE_VERSION}-linux-x64.tar.xz" \
    | tar -xJ -C /usr/local --strip-components=1 \
 && npm install -g @anthropic-ai/claude-code @openai/codex \
 && mkdir -p /tmp/home && chmod 1777 /tmp/home
