FROM debian:13.7-slim@sha256:eb593cf2c358cacef45ca0a424bbc7d30cfa3466265fc2662b9466a0ca6ba1c5

RUN apt-get update \
 && apt-get install --yes --no-install-recommends \
      ca-certificates curl unzip git cmake make gcc libc6-dev binutils \
      gcc-mingw-w64-x86-64 musl-tools wine \
 && rm -rf /var/lib/apt/lists/*

COPY chezmoi.sha256 /opt/chezmoi/chezmoi.sha256
RUN cd /opt/chezmoi \
 && for archive in $(awk '{print $2}' chezmoi.sha256); do \
      version=$(echo "$archive" | cut -d_ -f2); \
      curl --fail --silent --show-error --location --remote-name \
        "https://github.com/twpayne/chezmoi/releases/download/v$version/$archive"; \
    done \
 && sha256sum --check chezmoi.sha256 \
 && tar -xzf chezmoi_*_linux_amd64.tar.gz chezmoi && mv chezmoi /usr/local/bin/chezmoi \
 && unzip -q chezmoi_*_windows_amd64.zip chezmoi.exe && rm chezmoi_*

ENV HUMNO_TEST_CHEZMOI_WINDOWS=/opt/chezmoi/chezmoi.exe

# The checkout is mounted from the host and owned by another user, which git refuses as dubious ownership.
RUN git config --system --add safe.directory '*'

# Without a runtime directory wine prints an error line first, which breaks the anchored version tests.
RUN mkdir --mode=0700 /run/wine-runtime
ENV WINEDEBUG=-all XDG_RUNTIME_DIR=/run/wine-runtime
