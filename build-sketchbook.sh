#!/bin/sh
set -eu
cd "$(dirname "$0")"
if [ -n "${SKETCHBOOK_PYTHON:-}" ]; then
    exec "$SKETCHBOOK_PYTHON" -B -m tools.sketchbook.build "$@"
fi
if command -v python3.12 >/dev/null; then
    exec python3.12 -B -m tools.sketchbook.build "$@"
fi
exec uv run --no-project --python 3.12 python -B -m tools.sketchbook.build "$@"
