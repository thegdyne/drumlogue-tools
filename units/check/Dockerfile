# What the load check runs in, so that it works on a Mac. check.sh builds it, once only.
FROM ubuntu:24.04
RUN apt-get update && apt-get install -y --no-install-recommends ca-certificates git python3 python3-venv python3-pip \
    ninja-build pkg-config libglib2.0-dev gcc libc6-dev g++-arm-linux-gnueabihf && rm -rf /var/lib/apt/lists/*
COPY get-qemu.sh /tmp/
RUN bash /tmp/get-qemu.sh /usr/local
