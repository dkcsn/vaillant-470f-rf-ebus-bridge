#!/bin/sh
set -eu

here=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
node "$here/build_integration_model.js"
node "$here/test_model.js"
node "$here/test_normalizer.js"
node "$here/test_state_store.js"
