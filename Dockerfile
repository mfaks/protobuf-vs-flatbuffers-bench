# Pin the Alpine Linux version for lightweight reproducible builds.
FROM alpine:3.24.2

# Install build tools, Protobuf, and memory profiling tools without keeping the package cache.
RUN apk add --no-cache \
    build-base \
    cmake \
    git \
    protobuf-dev \
    protoc \
    valgrind \
    valgrind-scripts

# Use a working directory for project commands.
WORKDIR /workspace

# Run sh by default when the container starts.
CMD ["sh"]