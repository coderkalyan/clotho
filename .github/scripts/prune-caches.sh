#!/usr/bin/env bash
# Deletes every GitHub Actions cache entry of $GITHUB_REF but the newest of each family,
# which is the key up to its last `/`. GitHub itself deletes the oldest entries when the
# repository is over its quota, whichever platform they are for. Needs GH_TOKEN and GH_REPO.
set -euo pipefail

gh cache list --ref "$GITHUB_REF" --limit 1000 --json id,key,createdAt --jq '
    map(select(.key | contains("/")))
    | group_by(.key | sub("/[^/]*$"; ""))[]
    | sort_by(.createdAt)[:-1][]
    | "\(.id) \(.key)"' |
    while read -r id key; do
        echo "deleting $key"
        gh cache delete "$id"
    done
