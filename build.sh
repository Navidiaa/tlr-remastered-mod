#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")"
python="${PYTHON:-python3.12}"
if ! command -v "$python" >/dev/null; then
    echo "需要 Python 3.12。安装示例：brew install python@3.12" >&2
    exit 1
fi
exec "$python" tools/build.py "$@"
