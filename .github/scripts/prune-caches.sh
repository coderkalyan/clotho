#!/usr/bin/env bash
# Deletes the ccache entries of $GITHUB_REF that a newer one replaces. Every run saves one for
# each platform and restores only the newest, so no run can use the others. Every other kind of
# cache is left to GitHub, since a run with older pinned versions can still use an older entry.
# Needs GH_TOKEN and GH_REPO.
set -euo pipefail

gh cache list --ref "$GITHUB_REF" --key ccache- --limit 1000 --json id,key,createdAt --jq '
    group_by(.key | sub("/.*"; ""))[]
    | sort_by(.createdAt)[:-1][]
    | "\(.id) \(.key)"' |
    while read -r id key; do
        echo "deleting $key"
        gh cache delete "$id"
    done
