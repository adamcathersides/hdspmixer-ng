#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-or-later
# Prints whether the packages have to be built for what changed between two commits:
# "false" if it is only documentation, which is in no package, and else "true".
#
#   changes.sh BASE HEAD
set -euo pipefail
files=$(git diff --name-only --no-renames "$1" "$2") || { echo true; exit; }
if [[ -z $files ]] || grep -qvE '^(site/|docs/|\.github/ISSUE_TEMPLATE/|\.github/workflows/site\.yml$|README\.md$|packaging/(README|release-notes)\.md$)' <<<"$files"; then
    echo true
else
    echo false
fi
