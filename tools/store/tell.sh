#!/usr/bin/env bash
# A note to the repository's owner on the issue "Microsoft Store updates", once per text: GitHub notifies them.
#   GH_TOKEN=... tools/store/tell.sh "Fortuan 1.870.1740 is live in the Microsoft Store."
set -euo pipefail
repo=$GITHUB_REPOSITORY
title='Microsoft Store updates'
n=$(gh api "repos/$repo/issues?state=all&creator=github-actions%5Bbot%5D&per_page=100" --jq "[.[]|select(.title==\"$title\")][0].number // empty")
[ -n "$n" ] || n=$(gh api "repos/$repo/issues" -f title="$title" -f body='Which version of Fortuan reached the Microsoft Store. Written by store-package.yml.' --jq .number)
said=$(gh api --paginate "repos/$repo/issues/$n/comments?per_page=100" --jq '.[].body')
grep -qF -- "$1" <<<"$said" || gh api "repos/$repo/issues/$n/comments" -f body="@${repo%%/*} $1" --jq .html_url
