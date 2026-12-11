#!/bin/bash
# Cross-compiles the project for QNX. Usage: ./scripts/build.sh [make target]
set -euo pipefail

cd "$(dirname "$0")/.."
source scripts/env.sh
make "$@"
