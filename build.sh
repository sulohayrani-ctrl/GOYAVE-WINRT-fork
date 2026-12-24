#!/usr/bin/env bash
# Build the SC8830 DEBUG firmware and its Android kernel payload.
set -eo pipefail

if (( $# > 1 )) || [[ ${1:-DEBUG} != DEBUG ]]; then
  echo "Usage: STOCK_BOOT_IMG=/path/to/stock/boot.img $0 [DEBUG] (template optional; RELEASE is unsupported)" >&2
  exit 2
fi

root=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)
EDK2_TAG=edk2-stable202408.01
EDK2_REV=4dfdca63a93497203f197ec98ba20e2327e4afe4
edk2=${EDK2:-"$root/edk2"}
jobs=${JOBS:-2}
stock_boot_img=${STOCK_BOOT_IMG:-}
if [[ -n $stock_boot_img ]]; then
  if [[ ! -f $stock_boot_img ]]; then
    echo "STOCK_BOOT_IMG does not point to a file: $stock_boot_img" >&2
    exit 2
  fi
  stock_boot_img=$(realpath -- "$stock_boot_img")
fi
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
build_flags=()
if [[ ${SM_T116:-FALSE} != TRUE && ( ${SM_T116_1GB:-FALSE} == TRUE || ${EXPERIMENTAL_BGRX:-FALSE} == TRUE ) ]]; then
  echo "SM_T116_1GB and EXPERIMENTAL_BGRX require SM_T116=TRUE" >&2
  exit 2
fi
if [[ ${MMS449_POWER:-FALSE} == TRUE && ( ${SM_T116_1GB:-FALSE} != TRUE || ${GOYAVE_TOUCH:-FALSE} != TRUE ) ]]; then
  echo "MMS449_POWER requires the SM-T116 1 GiB touch build" >&2
  exit 2
fi
for flag in SM_T116 SM_T116_1GB MMS449_POWER EXPERIMENTAL_BGRX EXPERIMENTAL_ACPI SPRD_EVENT_TIMER GOYAVE_TOUCH DXE_QUIET; do
  case ${!flag:-FALSE} in
    TRUE) build_flags+=(-D "$flag=TRUE") ;;
    FALSE) ;;
    *) echo "$flag must be TRUE or FALSE" >&2; exit 2 ;;
  esac
done
build -a ARM -t GCC5 -b DEBUG -n "$jobs" -p SC8830Pkg/Devices/goyavewifi.dsc "${build_flags[@]}"

fd="$WORKSPACE/Build/SC8830Pkg/DEBUG_GCC5/FV/SC8830PKG_UEFI.fd"
python3 "$root/tools/make-kernel-payload.py" "$fd" "$root/out/kernel.img-kernel" "${GCC5_ARM_PREFIX}"

if [[ -n $stock_boot_img ]]; then
  python3 "$root/tools/repack-boot-image.py" "$stock_boot_img" "$root/out/kernel.img-kernel" "$root/out/boot.img"
fi
