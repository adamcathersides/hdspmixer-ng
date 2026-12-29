#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-or-later
# Prints a hash of all files of a commit that packages are built from: all but the
# documentation, which is in no package. The same hash means the same packages.
#
#   inputs.sh COMMIT
set -euo pipefail
documentation='site/|\.github/ISSUE_TEMPLATE/|\.github/workflows/site\.yml$|README\.md$|packaging/(README|release-notes)\.md$'
git ls-tree -r --full-tree "$1" | grep -vP "\t($documentation)" | sha256sum | cut -c1-40
