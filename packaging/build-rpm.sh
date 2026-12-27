#!/usr/bin/env bash
# Builds the Bayu RPMs (one per component, bayu-desktop the metapackage that
# pulls them in, nabau) in the AlmaLinux 10 build container and publishes them
# as a dnf repository in out/repo, ready for builder/. Icons, themes and
# wallpapers are noarch.
set -Eeuo pipefail
ROOT=$(realpath "$(dirname "$0")/..")
cd "$ROOT"

podman build -t bayu-builder ${ALMA_MIRROR:+--build-arg ALMA_MIRROR=$ALMA_MIRROR} \
  ${EPEL_MIRROR:+--build-arg EPEL_MIRROR=$EPEL_MIRROR} -f packaging/Containerfile packaging
podman run --rm -v "$ROOT":/src:Z -w /src bayu-builder packaging/rpmbuild.sh
mkdir -p out/repo && cp out/rpms/*.x86_64.rpm out/rpms/*.noarch.rpm out/repo/
podman run --rm -v "$ROOT/out/repo":/repo:Z bayu-builder createrepo_c -q --update /repo
ls -l out/repo/*.rpm
