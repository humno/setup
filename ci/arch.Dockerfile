FROM archlinux:base-20261108.0.623074@sha256:d4594bb2300cba11f41c2f27923eb56f63d9988909c402f9c95517d1e362c899

# The Arch Linux Archive's snapshot of the image's own day, so the packages the tests install do not move.
RUN echo 'Server = https://archive.archlinux.org/repos/2026/11/08/$repo/os/$arch' > /etc/pacman.d/mirrorlist \
 && pacman -Syy --noconfirm --disable-download-timeout \
 && pacman -S --noconfirm --needed --disable-download-timeout gcc make cmake git \
 && pacman -Scc --noconfirm

RUN git config --system --add safe.directory '*'
