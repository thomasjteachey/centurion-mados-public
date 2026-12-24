#!/usr/bin/env bash
# Put NVIDIA's DLSS SDK (headers, import library, nvngx_dlss.dll) into ThirdParty/DLSS, from NVIDIA's own repository.
# Its licence does not allow passing the SDK on, so it is not kept here.
set -Eeuo pipefail

tag=v310.9.16
commit=9981c6350dc58c0ce21f024fd65e31e851c31689
dest=$(cd "$(dirname "$0")/../.." && pwd)/ThirdParty/DLSS
files=(lib/Windows_x86_64/x64/nvsdk_ngx_d.lib lib/Windows_x86_64/rel/nvngx_dlss.dll)

if [ "$(cat "$dest/lib/.commit" 2>/dev/null)" = "$commit" ]; then
    echo "DLSS SDK $tag is already here"
    exit 0
fi

tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
git -c advice.detachedHead=false clone -q --depth 1 --branch "$tag" --filter=blob:none --no-checkout \
    https://github.com/NVIDIA/DLSS.git "$tmp/sdk"
if [ "$(git -C "$tmp/sdk" rev-parse HEAD)" != "$commit" ]; then
    echo "NVIDIA's $tag is no longer commit $commit; not using it" >&2
    exit 1
fi
git -C "$tmp/sdk" checkout -q HEAD -- include "${files[@]}"

mkdir -p "$dest/include"
cp "$tmp/sdk"/include/*.h "$dest/include/"
for file in "${files[@]}"; do
    install -D -m 644 "$tmp/sdk/$file" "$dest/$file"
done
echo "$commit" > "$dest/lib/.commit"
echo "DLSS SDK $tag is in $dest"
