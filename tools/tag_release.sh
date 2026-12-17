#!/usr/bin/env bash
# tools/tag_release.sh vMAJOR.MINOR.MICRO - tag a release. Every release is 2.x (the native renderer replaced
# Fast3D; owner 2026-12-17), so any other major is refused. Annotated tag at HEAD; pushing it is a separate step.
set -eu
cd "$(dirname "$0")/.."
TAG="${1:?usage: tools/tag_release.sh v2.X.Y}"
case "$TAG" in
  v2.[0-9]*.[0-9]*) ;;
  *) echo "tag_release: '$TAG' refused - releases are v2.MINOR.MICRO (2.x only)" >&2; exit 1 ;;
esac
git rev-parse -q --verify "refs/tags/$TAG" >/dev/null && { echo "tag_release: $TAG already exists" >&2; exit 1; }
[ -z "$(git status --porcelain --untracked-files=no)" ] || { echo "tag_release: tracked files are modified; commit first" >&2; exit 1; }
git tag -a "$TAG" -m "Turok 3DS $TAG"
echo "tagged $TAG at $(git rev-parse --short HEAD); push with: git push origin $TAG"
