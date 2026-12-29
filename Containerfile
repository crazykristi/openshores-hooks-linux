# The container that builds the hooks and the launcher:
#   podman build -t hazeron-linux-qt5 .
FROM ubuntu:22.04
ARG DEBIAN_FRONTEND=noninteractive
RUN apt-get update && apt-get install -y --no-install-recommends build-essential ca-certificates libgl1-mesa-dev libglu1-mesa-dev \
	libopenal-dev libqt5opengl5-dev libsdl2-dev pkg-config python3 qtbase5-dev qtbase5-dev-tools && rm -rf /var/lib/apt/lists/*
WORKDIR /src
