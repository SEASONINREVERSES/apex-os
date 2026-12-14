FROM ubuntu:26.04

ENV DEBIAN_FRONTEND=noninteractive
ENV TZ=UTC
ENV LC_ALL=C

RUN apt-get update && apt-get install -y --no-install-recommends \
    ca-certificates \
    curl \
    git \
    make \
    gcc \
    gcc-multilib \
    gcc-mingw-w64-x86-64 \
    nasm \
    mtools \
    dosfstools \
    e2fsprogs \
    xorriso \
    python3 \
    python3-pil \
    python3-yaml \
    fonts-dejavu-core \
    adwaita-icon-theme \
    zlib1g-dev \
    bison \
    flex \
    gawk \
    pkg-config \
    gnupg \
    xz-utils \
    && rm -rf /var/lib/apt/lists/*

RUN python3 - << 'PYEOF'
import json, subprocess

def first_line(cmd):
    r = subprocess.run(cmd, capture_output=True, text=True)
    out = (r.stdout or r.stderr or "").splitlines()
    return out[0].strip() if out else "unknown"

info = {
    "gcc": first_line(["gcc", "--version"]),
    "ld": first_line(["ld", "--version"]),
    "mingw_gcc": first_line(["x86_64-w64-mingw32-gcc", "--version"]),
    "mingw_ld": first_line(["x86_64-w64-mingw32-ld", "--version"]),
    "make": first_line(["make", "--version"]),
    "nasm": first_line(["nasm", "-v"]),
    "xorriso": first_line(["xorriso", "-version"]),
    "python3": first_line(["python3", "--version"]),
    "mtools": first_line(["mdir", "--version"]),
    "fsck_fat": first_line(["fsck.fat", "--version"]),
}
with open("/etc/apex-build-container-versions.json", "w", encoding="utf-8") as f:
    json.dump(info, f, indent=2, sort_keys=True)
    f.write("\n")
PYEOF

WORKDIR /workspace
