#!/usr/bin/env bash
# Build the SC8830 DEBUG firmware and its Android kernel payload.
set -eo pipefail

if (( $# > 1 )) || [[ ${1:-DEBUG} != DEBUG ]]; then
  echo "Usage: $0 [DEBUG] (the upstream RELEASE build can abort on hardware)" >&2
  exit 2
fi

root=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)
EDK2_TAG=edk2-stable202408.01
EDK2_REV=4dfdca63a93497203f197ec98ba20e2327e4afe4
edk2=${EDK2:-"$root/edk2"}
jobs=${JOBS:-2}
export GCC5_ARM_PREFIX=${GCC5_ARM_PREFIX:-arm-linux-gnueabi-}

if [[ ! $jobs =~ ^[1-9][0-9]*$ ]]; then
  echo "JOBS must be a positive integer" >&2
  exit 2
fi
for tool in git make "${HOST_CC:-gcc}" "${HOST_CXX:-g++}" python3 "${GCC5_ARM_PREFIX}gcc" "${GCC5_ARM_PREFIX}objcopy"; do
  if ! command -v "$tool" >/dev/null; then
    echo "Missing build dependency: $tool" >&2
    exit 1
  fi
done

if [[ ! -e $edk2 ]]; then
  git clone --branch "$EDK2_TAG" --depth 1 https://github.com/tianocore/edk2.git "$edk2"
fi
edk2=$(cd -- "$edk2" && pwd)
if [[ $(git -C "$edk2" rev-parse --verify HEAD) != "$EDK2_REV" ]]; then
  echo "EDK2 must point to a checkout of $EDK2_TAG ($EDK2_REV)" >&2
  exit 1
fi
git -C "$edk2" submodule update --init --depth 1 --jobs "$jobs"

export WORKSPACE="$root/workspace"
export PACKAGES_PATH="$edk2:$root"
export EDK_TOOLS_PATH="$edk2/BaseTools"
mkdir -p "$WORKSPACE"
make -C "$EDK_TOOLS_PATH" CC="${HOST_CC:-gcc}" CXX="${HOST_CXX:-g++}" EXTRA_OPTFLAGS=-Wno-error -j"$jobs"
cd "$edk2"
set -- # edksetup.sh reads the caller's positional arguments.
source ./edksetup.sh
cd "$WORKSPACE"
build -a ARM -t GCC5 -b DEBUG -n "$jobs" -p SC8830Pkg/Devices/goyavewifi.dsc

fd="$WORKSPACE/Build/SC8830Pkg/DEBUG_GCC5/FV/SC8830PKG_UEFI.fd"
python3 "$root/tools/make-kernel-payload.py" "$fd" "$root/out/kernel.img-kernel" "${GCC5_ARM_PREFIX}"
