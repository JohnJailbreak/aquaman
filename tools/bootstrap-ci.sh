#!/usr/bin/env bash
# Install into the job's private temporary directory. Nothing needs sudo.
set -euo pipefail
umask 022
: "${RUNNER_TEMP:?}" "${GITHUB_ENV:?}" "${GITHUB_PATH:?}"
THEOS="$RUNNER_TEMP/theos"
theos_rev=b2f08eedd885cc733dfd26efa1bc8995bcc4bafc
git init -q "$THEOS"
git -C "$THEOS" remote add origin https://github.com/theos/theos.git
git -C "$THEOS" fetch --no-tags --depth=1 origin "$theos_rev"
git -C "$THEOS" checkout -q --detach "$theos_rev"
git -C "$THEOS" submodule update --init --recursive --depth=1 --jobs 4
echo "THEOS=$THEOS" >> "$GITHUB_ENV"

fetch() {
    curl -fLsS --retry 4 --retry-all-errors "$1" -o "$2"
    printf '%s  %s\n' "$3" "$2" | shasum -a 256 -c -
}
sdk="$RUNNER_TEMP/iPhoneOS16.5.sdk.tar.xz"
fetch 'https://github.com/theos/sdks/releases/download/master-146e41f/iPhoneOS16.5.sdk.tar.xz' \
    "$sdk" 5e0fd3f01266cce4ce012d4a99b38eb56578fca40d09edc81cd83dee958202fb
mkdir -p "$THEOS/sdks" "$RUNNER_TEMP/aq-bin"
tar -xJf "$sdk" -C "$THEOS/sdks"
test -d "$THEOS/sdks/iPhoneOS16.5.sdk"

arch=$(uname -m)
case "$arch" in
    arm64) sha=99b8c3052c188184e259b9c512f8ceb7c40ca89e44c99bb96b38c4bd635ff4df ;;
    x86_64) sha=d15baf446b7908b202210f3d852e8ba794c6fba4d7f83fe55f9db89b2a2ff9f6 ;;
    *) echo "Unexpected macOS runner architecture $arch" >&2; exit 1 ;;
esac
fetch "https://github.com/ProcursusTeam/ldid/releases/download/v2.1.5-procursus8/ldid_macosx_$arch" \
    "$RUNNER_TEMP/aq-bin/ldid" "$sha"
chmod 755 "$RUNNER_TEMP/aq-bin/ldid"
echo "$RUNNER_TEMP/aq-bin" >> "$GITHUB_PATH"
xcodebuild -version
xcrun clang --version
