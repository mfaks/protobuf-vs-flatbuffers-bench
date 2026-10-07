FROM alpine:3.24.2

RUN apk add --no-cache \
    build-base \
    cmake \
    git \
    protobuf-dev \
    protoc \
    valgrind \
    valgrind-scripts

WORKDIR /workspace

CMD ["sh"]