#!/bin/bash
# Compila el proyecto. Uso: ./scripts/build.sh [objetivo de make]
set -euo pipefail

cd "$(dirname "$0")/.."
source scripts/env.sh
make "$@"