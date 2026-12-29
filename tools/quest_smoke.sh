#!/usr/bin/env bash
set -euo pipefail

if [[ $# != 1 ]]; then
    printf 'Usage: bash tools/quest_smoke.sh ANDROID_BUILD_DIRECTORY\n' >&2
    exit 2
fi

build=$1
fixtures=$build/generated/selftest
for file in "$build/runtime/selftest" "$build/runtime/pfboot" \
    "$fixtures"/{optest.txt,optest.aif,optest.img,optest_blob.bin}; do
    if [[ ! -f $file ]]; then
        printf 'Missing Android synthetic build file: %s\n' "$file" >&2
        exit 2
    fi
done

vectors=$(mktemp)
device_dir=
cleanup() {
    rm -f -- "$vectors"
    if [[ $device_dir =~ ^/data/local/tmp/doctorhauzer-smoke\.[[:alnum:]]+$ ]]; then
        adb shell "rm -rf -- '$device_dir'" || printf 'Remove %s from the device after reconnecting it.\n' "$device_dir" >&2
    fi
}
trap cleanup EXIT

# The generator writes absolute host paths into the vector file.
sed -E 's@^(image [[:xdigit:]]+ ).*/(optest\.img|optest_blob\.bin)$@\1\2@' \
    "$fixtures/optest.txt" > "$vectors"

adb shell getprop ro.product.model
adb shell getprop ro.build.version.sdk
device_dir=$(adb shell mktemp -d /data/local/tmp/doctorhauzer-smoke.XXXXXX | tr -d '\r')
if [[ ! $device_dir =~ ^/data/local/tmp/doctorhauzer-smoke\.[[:alnum:]]+$ ]]; then
    printf 'Unexpected temporary device directory: %s\n' "$device_dir" >&2
    exit 1
fi

adb push "$build/runtime/selftest" "$build/runtime/pfboot" \
    "$fixtures"/{optest.aif,optest.img,optest_blob.bin} "$device_dir/"
adb push "$vectors" "$device_dir/optest.txt"
adb shell "cd '$device_dir' && chmod 755 selftest pfboot &&
    ./selftest optest.txt &&
    ./pfboot optest.aif --max-calls 100 --trace 0 &&
    mkdir memtest && ./pfboot optest.aif --memtest memtest --ops 1000 --seed 7"
