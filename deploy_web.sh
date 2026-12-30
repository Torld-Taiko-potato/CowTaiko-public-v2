#!/usr/bin/env bash
# Web deployment is not configured in the public source tree.
set -euo pipefail
echo "deploy_web.sh: no deployment target configured" >&2
exit 1
