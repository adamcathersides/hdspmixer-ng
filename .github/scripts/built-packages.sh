#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-or-later
# Prints the ID of the run of packages.yml that has built all packages of a commit as they
# are released, or nothing if there is none.
#
# First it looks for a pull request that built the same files. Those runs have an artifact
# with the name tree-TREE, see packages.yml. Only branches of this repository count, because
# a pull request from a fork can come from anyone. Else it takes the run on main, and waits
# for it if it is not finished.
#
#   built-packages.sh COMMIT
#
# Needs gh, with GH_TOKEN and GH_REPO.
set -euo pipefail
commit=$1
tree=$(git rev-parse "$commit^{tree}")

complete() { # RUN: whether it has succeeded and still has all packages
    local result packages
    result=$(gh api "repos/$GH_REPO/actions/runs/$1" --jq .conclusion)
    [[ $result == success ]] || { echo "Run $1: ${result:-not finished}." >&2; return 1; }
    packages=$(gh api "repos/$GH_REPO/actions/runs/$1/artifacts" \
        --jq '[.artifacts[] | select(.expired | not) | .name | select(startswith("package-"))] | unique | length')
    [[ $packages == 4 ]] || { echo "Run $1 has $packages of 4 packages." >&2; return 1; }
}

candidates=$(gh api -X GET "repos/$GH_REPO/actions/artifacts" -f name="tree-$tree" --jq '
    .artifacts[] | select(.expired | not) | .workflow_run
    | select(.head_repository_id != null and .head_repository_id == .repository_id) | .id')
for run in $candidates; do
    # The name alone says nothing: another workflow could have given it.
    of=$(gh api "repos/$GH_REPO/actions/runs/$run" --jq '[.event, .path, .head_repository.full_name] | join(" ")')
    [[ $of == "pull_request .github/workflows/packages.yml $GH_REPO" ]] || { echo "Run $run: $of." >&2; continue; }
    if complete "$run"; then
        echo "The pull request's run $run has built the same files." >&2
        echo "$run"
        exit 0
    fi
done

run=$(gh api -X GET "repos/$GH_REPO/actions/workflows/packages.yml/runs" \
    -f head_sha="$commit" -f event=push -f branch=main --jq '.workflow_runs[0].id // empty')
[[ -n $run ]] || { echo "No run on main for $commit." >&2; exit 0; }
gh run watch "$run" --interval 30 >/dev/null
complete "$run" || exit 0
echo "$run"
