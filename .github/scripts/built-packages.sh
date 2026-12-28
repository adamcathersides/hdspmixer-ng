#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-or-later
# Prints the ID of the run of packages.yml on main that has built all packages of a
# commit, or nothing if there is none. Waits for a run that is not finished.
# Only pushes to main count: a pull request can come from anyone.
#
#   built-packages.sh COMMIT
#
# Needs gh, with GH_TOKEN and GH_REPO.
set -euo pipefail
commit=$1
run=$(gh api -X GET "repos/$GH_REPO/actions/workflows/packages.yml/runs" \
    -f head_sha="$commit" -f event=push -f branch=main --jq '.workflow_runs[0].id // empty')
[[ -n $run ]] || { echo "No run on main for $commit." >&2; exit 0; }
gh run watch "$run" --interval 30 >/dev/null
result=$(gh api "repos/$GH_REPO/actions/runs/$run" --jq .conclusion)
[[ $result == success ]] || { echo "Run $run: $result." >&2; exit 0; }
packages=$(gh api "repos/$GH_REPO/actions/runs/$run/artifacts" \
    --jq '[.artifacts[] | select(.expired | not) | .name | select(startswith("package-"))] | unique | length')
[[ $packages == 4 ]] || { echo "Run $run has $packages of 4 packages." >&2; exit 0; }
echo "$run"
