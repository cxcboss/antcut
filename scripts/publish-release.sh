#!/bin/bash
set -euo pipefail
root="$(cd "$(dirname "$0")/.." && pwd)"
cd "$root"
if [[ $# != 1 || ! -f "$1" ]]; then
    printf 'Usage: %s path/to/release-notes.md\n' "$0" >&2
    exit 2
fi
repo=cxcboss/antcut
version=$(sed -En 's/^project\(AntCut VERSION ([0-9]+\.[0-9]+\.[0-9]+) .*/\1/p' CMakeLists.txt)
tag="v$version"
[[ -n "$version" && -z "$(git status --porcelain)" ]]
[[ "$(git rev-parse "$tag^{commit}")" == "$(git rev-parse HEAD)" ]]
remote=$(git ls-remote origin "refs/tags/$tag^{}" "refs/tags/$tag")
printf '%s\n' "$remote" | cut -f1 | grep -Fxq "$(git rev-parse HEAD)"
prefix="AntCut_$version"
mac="${prefix}_macOS-arm64.zip"
win="${prefix}_Windows-x64.zip"
release_dir="${ANT_RELEASE_DIR:-$root/dist}"
release_dir="$(cd "$release_dir" && pwd)"
checks="$release_dir/SHA256SUMS.txt"
(
    cd "$release_dir"
    unzip -tq "$mac"
    unzip -tq "$win"
    shasum -a 256 "$mac" "$win" > "$checks"
)
gh release create "$tag" "$release_dir/$mac" "$release_dir/$win" "$checks" --repo "$repo" \
    --verify-tag --draft --title "剪辑蚁 $version" --notes-file "$1"
release_id=$(gh api "repos/$repo/releases" --jq ".[] | select(.tag_name == \"$tag\" and .draft) | .id")
[[ "$release_id" =~ ^[0-9]+$ ]]
while read -r checksum file; do
    expected="sha256:$checksum"
    for attempt in 1 2 3 4 5; do
        actual=$(gh api "repos/$repo/releases/$release_id/assets" \
            --jq ".[] | select(.name == \"$file\" and .state == \"uploaded\") | .digest")
        if [[ "$actual" == "$expected" ]]; then break; fi
        sleep 2
    done
    [[ "$actual" == "$expected" ]]
done < "$checks"
gh release edit "$tag" --repo "$repo" --draft=false --latest
