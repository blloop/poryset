#!/bin/bash
# Packages a built poryset.app as a standalone, zipped app, the way porymap
# ships on macOS: unzip it and run poryset.app. No installer.
#
#   packaging/macos/package.sh <path/to/poryset.app> <output.zip>
#
# Works on a copy, so the built app is left untouched. Needs macdeployqt (from
# the same Qt that built the app) on PATH.
set -euo pipefail

if [ $# -ne 2 ]; then
    echo "usage: $0 <path/to/poryset.app> <output.zip>" >&2
    exit 2
fi
APP="$1"
OUT="$2"
if [ ! -d "$APP" ]; then
    echo "error: $APP is not an app bundle" >&2
    exit 1
fi

STAGE="$(mktemp -d)"
trap 'rm -rf "$STAGE"' EXIT

cp -R "$APP" "$STAGE/poryset.app"
# Bundle the Qt frameworks and plugins into the copy, so it runs without Qt installed.
macdeployqt "$STAGE/poryset.app"
# macdeployqt rewrites the binaries, which breaks their signatures. Re-sign
# ad hoc so Apple Silicon will run it (it's still not a Developer ID signature).
codesign --force --deep --sign - "$STAGE/poryset.app"

mkdir -p "$(dirname "$OUT")"
rm -f "$OUT"
# ditto keeps the bundle's symlinks, permissions and signature intact.
ditto -c -k --keepParent "$STAGE/poryset.app" "$OUT"
echo "Created $OUT"
