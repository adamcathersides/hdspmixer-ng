#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-or-later
# Prints the ID of a run of packages.yml that has built all packages from the same files as
# those of a commit, or nothing if there is none.
#
# Those runs have an artifact with the name inputs-HASH, see packages.yml. Only branches of
# this repository count, because a pull request from a fork can come from anyone.
#
#   built-packages.sh COMMIT [--wait]
#
# With --wait it waits for the run on main for that commit, if there is no other.
# Needs gh, with GH_TOKEN and GH_REPO.
set -euo pipefail
commit=$1
hash=$("$(dirname "$0")/inputs.sh" "$commit")

complete() { # RUN: whether it has succeeded and still has all packages
    local result packages
    result=$(gh api "repos/$GH_REPO/actions/runs/$1" --jq .conclusion)
    [[ $result == success ]] || { echo "Run $1: ${result:-not finished}." >&2; return 1; }
    packages=$(gh api "repos/$GH_REPO/actions/runs/$1/artifacts" \
        --jq '[.artifacts[] | select(.expired | not) | .name | select(startswith("package-"))] | unique | length')
    [[ $packages == 4 ]] || { echo "Run $1 has $packages of 4 packages." >&2; return 1; }
}

candidates=$(gh api -X GET "repos/$GH_REPO/actions/artifacts" -f name="inputs-$hash" --jq '
    .artifacts[] | select(.expired | not) | .workflow_run
    | select(.head_repository_id != null and .head_repository_id == .repository_id) | .id')
for run in $candidates; do
    # The name alone says nothing: another workflow could have given it.
    of=$(gh api "repos/$GH_REPO/actions/runs/$run" --jq '[.path, .head_repository.full_name] | join(" ")')
    [[ $of == ".github/workflows/packages.yml $GH_REPO" ]] || { echo "Run $run: $of." >&2; continue; }
    if complete "$run"; then
        echo "Run $run has built the same files." >&2
        echo "$run"
        exit 0
    fi
done
[[ ${2:-} == --wait ]] || exit 0

run=$(gh api -X GET "repos/$GH_REPO/actions/workflows/packages.yml/runs" \
    -f head_sha="$commit" -f event=push -f branch=main --jq '.workflow_runs[0].id // empty')
[[ -n $run ]] || { echo "No run on main for $commit." >&2; exit 0; }
gh run watch "$run" --interval 30 >/dev/null
complete "$run" || exit 0
echo "$run"
