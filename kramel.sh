#!/usr/bin/env bash
# Written by: cyberknight777
# YAKB v2.0
# Copyright (c) 2022-2023 Cyber Knight <cyberknight755@gmail.com>
#
#			GNU GENERAL PUBLIC LICENSE
#			 Version 3, 29 June 2007
#
# Copyright (C) 2007 Free Software Foundation, Inc. <https://fsf.org/>
# Everyone is permitted to copy and distribute verbatim copies
# of this license document, but changing it is not allowed.
#
# Some Placeholders: [!] [*] [✓] [✗]

# Default defconfig to use for builds.
export CONFIG=phone1_defconfig

# Default directory where kernel is located in.
KDIR=$(pwd)
export KDIR

# Device name.
export DEVICE="Nothing Phone (1)"

# Device codename.
export CODENAME="spacewar"

# Target product passed to kbuild.
export TARGET_PRODUCT="lahaina-qgki"

# Kernel name used for localversion and zip name.
export KERNEL_NAME="Spacewar"

# Builder name.
export BUILDER="Willay24"

# Build user and host.
export KBUILD_BUILD_USER="${KBUILD_BUILD_USER:-Willay24}"
export KBUILD_BUILD_HOST="${KBUILD_BUILD_HOST:-Kali_GNU/Linux-2026.2}"

# Set AUTO_BUILD_IDENTITY=1 to use commit hash and branch as user and host.
if [ "${AUTO_BUILD_IDENTITY:-0}" == 1 ]; then
	KBUILD_BUILD_USER=$(git rev-parse --short=7 HEAD)
	KBUILD_BUILD_HOST=$(git symbolic-ref --short -q HEAD || git rev-parse --abbrev-ref HEAD)
	export KBUILD_BUILD_USER KBUILD_BUILD_HOST
fi

# Optional build tag for the zip name.
BUILD_TAG="${BUILD_TAG:-}"
BUILD_TAG="${BUILD_TAG// /-}"
BUILD_TAG="${BUILD_TAG//\//-}"
export BUILD_TAG

# Time zone for build dates.
export TZ=Europe/Kiev

# Date of build.
DATE=$(date +"%Y-%m-%d")
export DATE
BUILD_TIME=$(date +"%Y%m%d-%H%M")
export BUILD_TIME

# Kernel repository URL.
REPO_URL="${REPO_URL:-$(git config --get remote.origin.url 2>/dev/null |
	sed -e 's#^git@github.com:#https://github.com/#' -e 's#\.git$##')}"
export REPO_URL

# Commit hash of HEAD.
COMMIT_HASH=$(git rev-parse --short HEAD)
export COMMIT_HASH

# Debug variable to exempt stripping debug symbols from modules.
export DEBUG=0

# Build status. Set 1 for release builds. | Set 0 for bleeding edge builds.
if [ "${RELEASE}" == 1 ]; then
	export STATUS="Release"
else
	export STATUS="Bleeding-Edge"
fi

# Telegram Information. Enabled when TOKEN and CHATID are set.
TOKEN="${TOKEN:-${TELEGRAM_BOT_TOKEN:-}}"
CHATID="${CHATID:-${TELEGRAM_CHAT_ID:-}}"
export TOKEN CHATID
if [ -n "${TOKEN}" ] && [ -n "${CHATID}" ]; then
	export TGI=1
else
	export TGI=0
fi

# A function to send message(s) via Telegram's BOT api.
tg() {
	local response
	response=$(curl -sX POST https://api.telegram.org/bot"${TOKEN}"/sendMessage \
		-d chat_id="${CHATID}" \
		-d parse_mode=Markdown \
		-d disable_web_page_preview=true \
		-d text="$1")

	if ! echo "$response" | grep -q '"ok":true'; then
		local err
		err=$(echo "$response" | sed -n 's/.*"description":"\([^"]*\)".*/\1/p')
		echo -e "\n\e[1;31m[✗] tg(): Failed to send message: ${err:-Unknown error}\e[0m" >&2
		exit 1
	fi
}

# A function to send file(s) via Telegram's BOT api.
tgs() {
	local MD5 response
	MD5=$(md5sum "$1" | cut -d' ' -f1)

	response=$(curl -sX POST -F document=@"$1" https://api.telegram.org/bot"${TOKEN}"/sendDocument \
		-F "chat_id=${CHATID}" \
		-F "parse_mode=Markdown" \
		--form-string "caption=$2 | *MD5*: \`$MD5\`")

	if ! echo "$response" | grep -q '"ok":true'; then
		local err
		err=$(echo "$response" | sed -n 's/.*"description":"\([^"]*\)".*/\1/p')
		echo -e "\n\e[1;31m[✗] tgs(): Failed to send file '$1': ${err:-Unknown error}\e[0m" >&2
		exit 1
	fi
}

# A function to handle notifying errors.
abort() {

	if [[ ${TGI} == "1" ]]; then
		if [ -z "${2}" ]; then
			tg "*${1}*"
		else
			tgs "${2}" "*${1}*"
		fi
	fi

	echo -e "\n\e[1;31m[✗] ${1}\e[0m"
	exit 1
}

# Number of jobs to run.
PROCS=$(nproc --all)
export PROCS

# Compiler to use for builds. [clang|slim|xclang|gcc]
export COMPILER="${COMPILER:-clang}"

# Common directories setup.
OUT_DIR="${KDIR}/out"
DIST_DIR="${OUT_DIR}/dist"
AK3="${KDIR}/anykernel3-${CODENAME}"
ZIP_DIR="${OUT_DIR}/AnyKernel3"

# AnyKernel3 repository and branch.
AK3_URL="${AK3_URL:-https://github.com/William24hmar/AnyKernel3.git}"
AK3_BRANCH="${AK3_BRANCH:-master}"

# Toolchains directory.
TC_DIR="${TC_DIR:-$(cd "${KDIR}/.." && pwd)/Nothing-Built}"

# Slim LLVM setup.
SLIM_BASE_URL="https://mirrors.edge.kernel.org/pub/tools/llvm/files"
SLIM_LLVM_VERSION="${SLIM_LLVM_VERSION:-latest}"

# XClang setup.
XCLANG_TAG="${XCLANG_TAG:-xclangpolly-thinlto-23.1.5}"
XCLANG_ASSET="${XCLANG_ASSET:-XClang-23.1.5-Polly.tar.gz}"
XCLANG_SHA256="${XCLANG_SHA256:-959011d525fa81571bdd54938114063243522bfb3f2d6d5727fa6c5c01ca6344}"

# Set USE_CCACHE=1 to use ccache.
CCACHE_PREFIX=""
if [ "${USE_CCACHE:-0}" == 1 ]; then
	if hash ccache 2>/dev/null; then
		CCACHE_PREFIX="ccache "
	else
		echo -e "\e[1;93m[!] USE_CCACHE=1 but ccache is not installed, continuing without it.\e[0m"
	fi
fi

# Neutron Clang setup.
NEUTRON_RELEASE="06092026"
NEUTRON_SHA256="531083928c8e37f6b31e324dbfd0b5a8323f989b1c57ff2c1368b889b5b1bd30"

# Eva GCC setup.
EVA_RELEASE="15112026"
EVA_SHA256="73af7eb159aae5974811f719a868d502b34c9a391f66e33f539f3324242cee5b"

# Kernel build outputs.
IMAGE="${OUT_DIR}/arch/arm64/boot/Image"
BOOT_DIR="${OUT_DIR}/arch/arm64/boot"

# vendor_dlkm packaging files directory.
DLKM_SRC="${KDIR}/scripts/dlkm"

# vendor_ramdisk modules setup. Everything else goes to vendor_dlkm.
VENDOR_RAMDISK_MODULES=(
	fts_tp.ko
	q6_pdr_dlkm.ko
	q6_notifier_dlkm.ko
	snd_event_dlkm.ko
	apr_dlkm.ko
	adsp_loader_dlkm.ko
)

# modules.load for vendor_dlkm (load order matters, keep it as is).
VENDOR_DLKM_MODULES_LOAD=(
	adsp_loader_dlkm.ko
	apr_dlkm.ko
	bolero_cdc_dlkm.ko
	bt_fm_slim.ko
	btpower.ko
	e4000.ko
	fc0011.ko
	fc0012.ko
	fc0013.ko
	fc2580.ko
	fts_tp.ko
	goodix_fp.ko
	hdmi_dlkm.ko
	hid-aksys.ko
	it913x.ko
	llcc_perfmon.ko
	m88rs6000t.ko
	machine_dlkm.ko
	max2165.ko
	mbhc_dlkm.ko
	mc44s803.ko
	msi001.ko
	mt2060.ko
	mt2063.ko
	mt20xx.ko
	mt2131.ko
	mt2266.ko
	mxl301rf.ko
	mxl5005s.ko
	mxl5007t.ko
	native_dlkm.ko
	pinctrl_lpi_dlkm.ko
	pinctrl_wcd_dlkm.ko
	platform_dlkm.ko
	q6_dlkm.ko
	q6_notifier_dlkm.ko
	q6_pdr_dlkm.ko
	qca_cld3_qca6750.ko
	qcom_edac.ko
	qm1d1b0004.ko
	qm1d1c0042.ko
	qt1010.ko
	r820t.ko
	rdbg.ko
	rmnet_core.ko
	rmnet_ctl.ko
	rmnet_offload.ko
	rmnet_shs.ko
	rx_macro_dlkm.ko
	si2157.ko
	slimbus.ko
	slimbus-ngd.ko
	snd_event_dlkm.ko
	stub_dlkm.ko
	swr_ctrl_dlkm.ko
	swr_dlkm.ko
	swr_dmic_dlkm.ko
	swr_haptics_dlkm.ko
	tda18212.ko
	tda18218.ko
	tda18250.ko
	tda9887.ko
	tea5761.ko
	tea5767.ko
	tfa98xx_dlkm.ko
	tua9001.ko
	tuner-simple.ko
	tuner-types.ko
	tuner-xc2028.ko
	tx_macro_dlkm.ko
	va_macro_dlkm.ko
	wcd938x_dlkm.ko
	wcd938x_slave_dlkm.ko
	wcd9xxx_dlkm.ko
	wcd_core_dlkm.ko
	wsa883x_dlkm.ko
	wsa_macro_dlkm.ko
	xc4000.ko
	xc5000.ko
)

# modules.load.recovery (also used as modules.load for the vendor_ramdisk fragment).
# Same list as VENDOR_RAMDISK_MODULES, so there is a single source of truth.
VENDOR_RAMDISK_MODULES_LOAD=("${VENDOR_RAMDISK_MODULES[@]}")

# Set PF_RD=0 to skip shipping modules.load.recovery in the zip.
PF_RD="${PF_RD:-1}"

# depmod based vendor_dlkm / vendor_ramdisk packaging directories.
DLKM_DEPMOD_DIR="${OUT_DIR}/vendor_dlkm_depmod"
VNDR_DEPMOD_DIR="${OUT_DIR}/vendor_ramdisk_depmod"
DEPMOD_DIR="lib/modules/0.0"
DLKM_MODULES_DIR_FULL="${DLKM_DEPMOD_DIR}/${DEPMOD_DIR}/vendor/lib/modules"
VNDR_MODULES_DIR_FULL="${VNDR_DEPMOD_DIR}/${DEPMOD_DIR}/lib/modules"

# vendor_dlkm blocklisted modules setup.
BLOCKLIST_MODULES=(hlcan slcan can327 8188eu 88XXau 8814au)

# Requirements
if [ "${CI:-0}" != 1 ]; then
	if ! hash make curl git zip find tar zstd xz 2>/dev/null; then
		abort "Failed to find make, curl, git, zip, find, tar, zstd and xz!"
	fi
fi

# A function to download and verify a toolchain.
fetch_toolchain() {
	local name="$1" release="$2" sha="$3" url="$4" asset="$5" probe="$6" tarflag="${7:-}" strip="${8:-1}"
	local dest="${TC_DIR}/${name}" stage

	if [ -x "${dest}/bin/${probe}" ] && [ "$(cat "${dest}/.release" 2>/dev/null)" = "${release}" ]; then
		return 0
	fi

	echo -e "\n\e[1;93m[*] Downloading ${name} ${release}! \e[0m"
	mkdir -p "${TC_DIR}" || return 1
	stage=$(mktemp -d "${TC_DIR}/.${name}.XXXXXX") || return 1

	curl -fL --retry 3 "${url}/${asset}" -o "${stage}/${asset}" || {
		rm -rf "${stage}"
		return 1
	}

	printf '%s  %s\n' "${sha}" "${stage}/${asset}" | sha256sum --check --status || {
		echo -e "\e[1;31m[✗] ${name} archive checksum mismatch!\e[0m"
		rm -rf "${stage}"
		return 1
	}

	mkdir -p "${stage}/install" || {
		rm -rf "${stage}"
		return 1
	}
	# shellcheck disable=SC2086
	tar ${tarflag} -xf "${stage}/${asset}" -C "${stage}/install" --strip-components="${strip}" &&
		[ -x "${stage}/install/bin/${probe}" ] || {
		echo -e "\e[1;31m[✗] Failed to extract or validate ${name}!\e[0m"
		rm -rf "${stage}"
		return 1
	}
	printf '%s\n' "${release}" >"${stage}/install/.release" || {
		rm -rf "${stage}"
		return 1
	}

	[ ! -e "${dest}" ] || mv "${dest}" "${stage}/previous" || {
		rm -rf "${stage}"
		return 1
	}
	mv "${stage}/install" "${dest}" || {
		[ ! -e "${stage}/previous" ] || mv "${stage}/previous" "${dest}"
		rm -rf "${stage}"
		return 1
	}
	rm -rf "${stage}"
	echo -e "\n\e[1;32m[✓] ${name} ${release} is ready! \e[0m"
}

# A function to resolve the Slim LLVM version.
resolve_slim_version() {
	local req="${SLIM_LLVM_VERSION}" available
	req=$(echo "${req}" | xargs)
	req="${req#llvm-}"
	req="${req#v}"

	if [[ ${req} =~ ^[0-9]+\.[0-9]+\.[0-9]+$ ]]; then
		SLIM_VER="${req}"
		return 0
	fi
	if [ -n "${req}" ] && [ "${req,,}" != "latest" ]; then
		echo -e "\e[1;31m[✗] Invalid Slim LLVM version '${req}' (use x.y.z or latest)!\e[0m"
		return 1
	fi

	available=$(curl -fsSL --retry 3 "${SLIM_BASE_URL}/" |
		grep -oE 'llvm-[0-9]+\.[0-9]+\.[0-9]+-x86_64\.tar\.xz' |
		sed -E 's/^llvm-(.*)-x86_64\.tar\.xz$/\1/' | sort -uV)
	[ -n "${available}" ] || {
		echo -e "\e[1;31m[✗] Could not list Slim LLVM versions from ${SLIM_BASE_URL}/\e[0m"
		return 1
	}
	SLIM_VER=$(printf '%s\n' "${available}" | tail -n 1)
}

# A function to download and verify Slim LLVM.
fetch_slim_llvm() {
	resolve_slim_version || return 1
	local name="llvm-${SLIM_VER}-x86_64"
	local dl="${TC_DIR}/downloads"
	local tarball="${dl}/${name}.tar.xz"
	local stage sums expected actual

	[ -x "${TC_DIR}/${name}/bin/clang" ] && return 0

	mkdir -p "${dl}" || return 1
	if [ ! -f "${tarball}" ]; then
		echo -e "\n\e[1;93m[*] Downloading Slim LLVM ${SLIM_VER}! \e[0m"
		curl -fL --retry 3 "${SLIM_BASE_URL}/${name}.tar.xz" -o "${tarball}.part" || {
			rm -f "${tarball}.part"
			return 1
		}
		mv "${tarball}.part" "${tarball}" || return 1
	else
		echo -e "\n\e[1;93m[*] Using cached Slim LLVM ${SLIM_VER} tarball! \e[0m"
	fi

	sums=$(curl -fsSL --retry 3 "${SLIM_BASE_URL}/sha256sums.asc" 2>/dev/null)
	expected=$(printf '%s\n' "${sums}" | awk -v f="${name}.tar.xz" '$2==f {print $1; exit}')
	if [ -n "${expected}" ]; then
		actual=$(sha256sum "${tarball}" | cut -d' ' -f1)
		if [ "${expected}" != "${actual}" ]; then
			echo -e "\e[1;31m[✗] Slim LLVM tarball checksum mismatch!\e[0m"
			rm -f "${tarball}"
			return 1
		fi
	else
		echo -e "\e[1;93m[!] No published checksum found for ${name}.tar.xz, skipping verification.\e[0m"
	fi

	stage=$(mktemp -d "${TC_DIR}/.slim.XXXXXX") || return 1
	tar -xJf "${tarball}" -C "${stage}" && [ -x "${stage}/${name}/bin/clang" ] || {
		echo -e "\e[1;31m[✗] Failed to extract or validate Slim LLVM!\e[0m"
		rm -rf "${stage}"
		return 1
	}
	mv "${stage}/${name}" "${TC_DIR}/${name}" || {
		rm -rf "${stage}"
		return 1
	}
	rm -rf "${stage}"
	echo -e "\n\e[1;32m[✓] Slim LLVM ${SLIM_VER} is ready! \e[0m"
}

# A function to check if a clang toolchain runs on this system.
check_llvm_runs() {
	local bindir="${1}/bin" label="${2}" tool missing=""
	for tool in clang ld.lld; do
		[ -x "${bindir}/${tool}" ] || continue
		if ! "${bindir}/${tool}" --version >/dev/null 2>&1; then
			missing=$(ldd "${bindir}/${tool}" 2>/dev/null | awk '/not found/ {print $1}' | sort -u | tr '\n' ' ')
			echo -e "\e[1;31m[✗] ${label}: ${tool} cannot run on this system.\e[0m"
			[ -n "${missing}" ] && echo -e "\e[1;31m    Missing shared libraries: ${missing}\e[0m"
			if [[ ${missing} == *libxml2.so.2* ]]; then
				echo -e "\e[1;31m    libxml2.so.2 ships with Ubuntu 24.04 (package 'libxml2'); Ubuntu 26.04 only has libxml2.so.16.\e[0m"
				echo -e "\e[1;31m    On GitHub Actions use 'runs-on: ubuntu-24.04' instead of 'ubuntu-latest'.\e[0m"
			fi
			return 1
		fi
	done
}

# Common make arguments.
MAKE=(
	O="${OUT_DIR}"
	ARCH=arm64
	SUBARCH=arm64
	DTC_FLAGS=-q
	TARGET_PRODUCT="${TARGET_PRODUCT}"
	KCFLAGS=-Wno-error=unused-function
	KBUILD_BUILD_USER="${KBUILD_BUILD_USER}"
	KBUILD_BUILD_HOST="${KBUILD_BUILD_HOST}"
)

if [[ ${COMPILER} == gcc ]]; then
	hash arm-linux-gnueabi-gcc 2>/dev/null ||
		abort "arm-linux-gnueabi-gcc not found! Install gcc-arm-linux-gnueabi (32-bit compat vDSO)."

	fetch_toolchain EVA "${EVA_RELEASE}" "${EVA_SHA256}" \
		"https://github.com/mvaisakh/gcc-build/releases/download/${EVA_RELEASE}" \
		"eva-gcc-arm64-${EVA_RELEASE}.xz" aarch64-elf-gcc "" 1 || abort "Failed to set up Eva GCC!"

	export PATH="${TC_DIR}/EVA/bin:${PATH}"
	[ "$(aarch64-elf-gcc -dumpmachine 2>/dev/null)" = "aarch64-elf" ] ||
		abort "Eva GCC cannot run on this system (aarch64-elf-gcc -dumpmachine failed)!"

	export CROSS_COMPILE="aarch64-elf-"
	export CROSS_COMPILE_ARM32="arm-linux-gnueabi-"

	KBUILD_COMPILER_STRING=$(aarch64-elf-gcc --version | head -n 1)
	export KBUILD_COMPILER_STRING
	LINKER="${TC_DIR}/EVA/bin/aarch64-elf-ld"
	MAKE+=(
		KBUILD_COMPILER_STRING="${KBUILD_COMPILER_STRING}"
		CROSS_COMPILE=aarch64-elf-
		CROSS_COMPILE_ARM32=arm-linux-gnueabi-
		CROSS_COMPILE_COMPAT=arm-linux-gnueabi-
		LD="${LINKER}"
		HOSTLD=aarch64-elf-ld
		AR=aarch64-elf-ar
		AS=aarch64-elf-as
		NM=aarch64-elf-nm
		OBJDUMP=aarch64-elf-objdump
		OBJCOPY=aarch64-elf-objcopy
		CC="${CCACHE_PREFIX}aarch64-elf-gcc"
		GCC_LTO=1
		GRAPHITE=1
	)

elif [[ ${COMPILER} == clang ]]; then
	fetch_toolchain NEUTRON "${NEUTRON_RELEASE}" "${NEUTRON_SHA256}" \
		"https://github.com/Neutron-Toolchains/clang-build-catalogue/releases/download/${NEUTRON_RELEASE}" \
		"neutron-clang-${NEUTRON_RELEASE}.tar.zst" clang --zstd || abort "Failed to set up Neutron Clang!"

	export PATH="${TC_DIR}/NEUTRON/bin:${PATH}"
	check_llvm_runs "${TC_DIR}/NEUTRON" "Neutron Clang" || abort "Neutron Clang cannot run on this system!"

	export CLANG_TRIPLE="aarch64-linux-gnu-"
	export CROSS_COMPILE="aarch64-linux-gnu-"
	export CROSS_COMPILE_ARM32="arm-linux-gnueabi-"

	KBUILD_COMPILER_STRING=$(clang -v 2>&1 | head -n 1 | sed 's/(https..*//' | sed 's/ version//')
	export KBUILD_COMPILER_STRING
	LINKER="${TC_DIR}/NEUTRON/bin/ld.lld"
	MAKE+=(
		KBUILD_COMPILER_STRING="${KBUILD_COMPILER_STRING}"
		LLVM=1
		LLVM_IAS=1
		CC="${CCACHE_PREFIX}clang"
		HOSTLD=ld.lld
		CROSS_COMPILE=aarch64-linux-gnu-
		CROSS_COMPILE_ARM32=arm-linux-gnueabi-
		CROSS_COMPILE_COMPAT=arm-linux-gnueabi-
		CLANG_TRIPLE=aarch64-linux-gnu-
	)
elif [[ ${COMPILER} == slim || ${COMPILER} == xclang ]]; then
	if [[ ${COMPILER} == slim ]]; then
		fetch_slim_llvm || abort "Failed to set up Slim LLVM!"
		LLVM_DIR="${TC_DIR}/llvm-${SLIM_VER}-x86_64"
	else
		fetch_toolchain XCLANG "${XCLANG_TAG}" "${XCLANG_SHA256}" \
			"https://github.com/Steambot12/XClang-Binaries/releases/download/${XCLANG_TAG}" \
			"${XCLANG_ASSET}" clang "" 0 || abort "Failed to set up XClang!"
		LLVM_DIR="${TC_DIR}/XCLANG"
	fi
	export PATH="${LLVM_DIR}/bin:${PATH}"
	check_llvm_runs "${LLVM_DIR}" "${COMPILER}" || abort "The ${COMPILER} toolchain cannot run on this system!"

	KBUILD_COMPILER_STRING=$(clang -v 2>&1 | head -n 1 | sed 's/(https..*//' | sed 's/ version//')
	export KBUILD_COMPILER_STRING
	LINKER="${LLVM_DIR}/bin/ld.lld"
	MAKE+=(KBUILD_COMPILER_STRING="${KBUILD_COMPILER_STRING}")
	if [[ ${COMPILER} == slim ]]; then
		MAKE+=(
			LLVM=1
			LLVM_IAS=1
			CC="${CCACHE_PREFIX}clang"
			AR=llvm-ar
			NM=llvm-nm
			LD="ld.lld -S"
			OBJCOPY=llvm-objcopy
			OBJDUMP=llvm-objdump
			STRIP=llvm-strip
			CLANG_TRIPLE=aarch64-linux-gnu-
			CROSS_COMPILE=aarch64-linux-gnu-
			CROSS_COMPILE_ARM32=arm-linux-gnueabi-
			CROSS_COMPILE_COMPAT=arm-linux-gnueabi-
		)
	else
		MAKE+=(
			CC="${CCACHE_PREFIX}clang"
			LD=ld.lld
			AR=llvm-ar
			NM=llvm-nm
			OBJCOPY=llvm-objcopy
			OBJDUMP=llvm-objdump
			STRIP=llvm-strip
			CROSS_COMPILE=aarch64-linux-gnu-
		)
	fi
else
	abort "Unknown COMPILER '${COMPILER}'! Use COMPILER=clang, COMPILER=slim, COMPILER=xclang or COMPILER=gcc."
fi

if [ ! -d "${AK3}" ]; then
	git clone --depth=1 "${AK3_URL}" -b "${AK3_BRANCH}" "${AK3}" ||
		abort "Failed to download AnyKernel3!"
fi

if [ ! -f "${KDIR}/version" ]; then
	printf 'ver=r1\nnum=1\n' >"${KDIR}/version"
	echo -e "\n\e[1;93m[!] No 'version' file found, created a default one (ver=r1, num=1).\e[0m"
fi

KBUILD_BUILD_VERSION=$(grep '^num=' version | cut -d= -f2)
export KBUILD_BUILD_VERSION
VERSION=$(grep '^ver=' version | cut -d= -f2)
kver="${KBUILD_BUILD_VERSION}"
zipn="${KERNEL_NAME}${BUILD_TAG:+-${BUILD_TAG}}-${VERSION}-${BUILD_TIME}"

# A function to exit on SIGINT.
exit_on_signal_SIGINT() {
	abort "Operation cancelled by user!"
}
trap exit_on_signal_SIGINT SIGINT

# A function to clean kernel source prior building.
clean() {
	echo -e "\n\e[1;93m[*] Removing ${OUT_DIR} directory! \e[0m"
	make mrproper >/dev/null 2>&1 || true
	rm -rf "${OUT_DIR}" || abort "Failed to remove output directory!"
	echo -e "\n\e[1;32m[✓] Removed ${OUT_DIR}! \e[0m"
}

# A function to generate .config from the defconfig.
genconfig() {
	mkdir -p "${DIST_DIR}" || abort "Failed to create distribution output directory!"
	echo -e "\n\e[1;93m[*] Generating .config from ${CONFIG}! \e[0m"
	make "${MAKE[@]}" "${CONFIG}" || abort "Failed to generate .config from ${CONFIG}!"
}

# A function to generate .config with compiler specific tweaks.
mkcfg() {
	genconfig
	if [[ ${COMPILER} == slim ]]; then
		echo -e "\n\e[1;93m[*] Slim LLVM has no 32-bit target, disabling COMPAT_VDSO and THUMB2_COMPAT_VDSO! \e[0m"
		"${KDIR}"/scripts/config --file "${OUT_DIR}/.config" \
			--disable COMPAT_VDSO \
			--disable THUMB2_COMPAT_VDSO || abort "Failed to disable the compat vDSO!"
		make "${MAKE[@]}" olddefconfig || abort "Failed to refresh .config after tweaks!"
	fi
}

# A function to regenerate defconfig.
rgn() {
	genconfig
	echo -e "\n\e[1;93m[*] Regenerating defconfig! \e[0m"
	make "${MAKE[@]}" savedefconfig || abort "Failed to run 'make savedefconfig'!"
	cp "${OUT_DIR}"/defconfig "${KDIR}"/arch/arm64/configs/"${CONFIG}" ||
		abort "Failed to copy defconfig file!"
	echo -e "\n\e[1;32m[✓] Defconfig regenerated! \e[0m"
}

# A function to open a menu based program to update current config.
mcfg() {
	genconfig
	echo -e "\n\e[1;93m[*] Making menuconfig! \e[0m"
	make "${MAKE[@]}" menuconfig || abort "Failed to run 'make menuconfig'!"
	make "${MAKE[@]}" savedefconfig || abort "Failed to run 'make savedefconfig'!"
	cp "${OUT_DIR}"/defconfig "${KDIR}"/arch/arm64/configs/"${CONFIG}" ||
		abort "Failed to copy defconfig file!"
	echo -e "\n\e[1;32m[✓] Saved modifications! \e[0m"
}

# A function to prepare UAPI headers for KernelSU.
ksu_headers() {
	grep -q '^CONFIG_KSU=[ym]$' "${OUT_DIR}/.config" || return 0
	echo -e "\n\e[1;93m[*] Preparing UAPI headers for KernelSU preinit! \e[0m"
	make -j"$PROCS" "${MAKE[@]}" headers || abort "Failed to prepare KernelSU UAPI headers!"
	[ -f "${OUT_DIR}/usr/include/linux/unistd.h" ] ||
		abort "KernelSU preinit UAPI headers were not generated!"
}

# A function to link all dtb files into one.
link_dtbs() {
	echo -e "\n\e[1;93m[*] Linking all dtb files! \e[0m"
	mkdir -p "${BOOT_DIR}"
	find "${BOOT_DIR}/dts" -name '*.dtb' -print0 | sort -z | xargs -0 cat >"${BOOT_DIR}/dtb" ||
		abort "Failed to link dtb files!"
	[ -s "${BOOT_DIR}/dtb" ] || abort "No dtb files were produced!"
	echo -e "\n\e[1;32m[✓] Linked dtb files! \e[0m"
}

# A function to copy built files to the dist directory.
dist_copy() {
	if [ -f "${1}" ]; then
		cp -p "${1}" "${DIST_DIR}"/ || abort "Failed to copy $(basename "${1}")!"
	elif [ "${2}" == 1 ]; then
		abort "Missing build output: ${1}"
	else
		echo -e "\e[1;93m[!] $(basename "${1}") was not produced, skipping.\e[0m"
	fi
}

# A function to build the kernel.
img() {
	if [[ ${TGI} == "1" ]]; then
		tg "
*Build Number*: \`${kver}\`
*Status*: \`${STATUS}\`
*Builder*: \`${BUILDER}\`
*Core count*: \`$(nproc --all)\`
*Device*: \`${DEVICE} [${CODENAME}]\`
*Kernel Version*: \`$(make kernelversion 2>/dev/null)\`
*Date*: \`$(date)\`
*Zip Name*: \`${zipn}\`
*Compiler*: \`${KBUILD_COMPILER_STRING}\`
*Linker*: \`$("${LINKER}" -v | head -n 1 | sed 's/([^)]*)//g' | sed -e 's/  */ /g' -e 's/[[:space:]]*$//')\`
*Branch*: \`$(git rev-parse --abbrev-ref HEAD)\`
*Last Commit*: [${COMMIT_HASH}](${REPO_URL}/commit/${COMMIT_HASH})
"
	fi
	mkcfg
	ksu_headers
	echo -e "\n\e[1;93m[*] Building kernel! \e[0m"
	local BUILD_START BUILD_END DIFF rc
	BUILD_START=$(date +"%s")
	make -j"$PROCS" "${MAKE[@]}" 2>&1 | tee "${KDIR}/log.txt"
	rc=${PIPESTATUS[0]}
	BUILD_END=$(date +"%s")
	DIFF=$((BUILD_END - BUILD_START))
	[ -n "${CCACHE_PREFIX}" ] && ccache -s
	if [ "${rc}" -eq 0 ] && [ -f "${IMAGE}" ]; then
		if [[ ${TGI} == "1" ]]; then
			tg "*Kernel built after $((DIFF / 60)) minute(s) and $((DIFF % 60)) second(s)*!"
		fi
		echo -e "\n\e[1;32m[✓] Kernel built after $((DIFF / 60)) minute(s) and $((DIFF % 60)) second(s)! \e[0m"
		link_dtbs
		echo -e "\n\e[1;93m[*] Copying built files! \e[0m"
		dist_copy "${IMAGE}" 1
		dist_copy "${BOOT_DIR}/dtb" 1
		dist_copy "${BOOT_DIR}/dtb.img" 0
		dist_copy "${BOOT_DIR}/dtbo.img" 0
		echo -e "\n\e[1;32m[✓] Copied built files! \e[0m"
	else
		abort "Failed to build kernel!" "${KDIR}/log.txt"
	fi
}

# A function to build DTBs.
dtb() {
	mkcfg
	echo -e "\n\e[1;93m[*] Building DTBS and DTBO! \e[0m"
	make -j"$PROCS" "${MAKE[@]}" dtbs || abort "Failed to build dtbs!"
	make -j"$PROCS" "${MAKE[@]}" dtbo.img ||
		echo -e "\e[1;93m[!] dtbo.img target not available, skipping.\e[0m"
	link_dtbs
	echo -e "\n\e[1;93m[*] Copying DTBS and DTBO images! \e[0m"
	dist_copy "${BOOT_DIR}/dtb" 1
	dist_copy "${BOOT_DIR}/dtb.img" 0
	dist_copy "${BOOT_DIR}/dtbo.img" 0
	echo -e "\n\e[1;32m[✓] Copied DTBS and DTBO images! \e[0m"
}

# A function to build and install modules.
mod() {
	if [[ ${TGI} == "1" ]]; then
		tg "*Building modules!*"
	fi
	mkcfg
	if ! grep -q '^CONFIG_MODULES=y$' "${OUT_DIR}/.config"; then
		echo -e "\n\e[1;93m[!] CONFIG_MODULES is not set, everything is built-in. Nothing to do.\e[0m"
		return 0
	fi
	echo -e "\n\e[1;93m[*] Building modules! \e[0m"
	make -j"$PROCS" "${MAKE[@]}" modules || abort "Failed to build modules!"
	rm -rf "${OUT_DIR}/modules_inst"
	local strip=()
	[[ ${DEBUG} == '0' ]] && strip=(INSTALL_MOD_STRIP=1)
	make "${MAKE[@]}" "${strip[@]}" INSTALL_MOD_PATH="${OUT_DIR}/modules_inst" modules_install ||
		abort "Failed to install modules!"
	echo -e "\n\e[1;32m[✓] Built modules! \e[0m"
}

# A function to build kernel UAPI kernel headers.
hdr() {
	if [[ ${TGI} == "1" ]]; then
		tg "*Building UAPI kernel headers!*"
	fi
	mkcfg
	echo -e "\n\e[1;93m[*] Building UAPI kernel headers! \e[0m"
	make -j"$PROCS" "${MAKE[@]}" INSTALL_HDR_PATH="${OUT_DIR}"/kernel_uapi_headers/usr headers_install ||
		abort "Failed to build UAPI kernel headers!"
	find "${OUT_DIR}"/kernel_uapi_headers '(' -name ..install.cmd -o -name .install ')' -exec rm '{}' +
	tar -czf "${OUT_DIR}"/kernel-uapi-headers.tar.gz --directory="${OUT_DIR}"/kernel_uapi_headers usr/ ||
		abort "Failed to create a GZ-compressed tarball for UAPI kernel headers!"
	cp -p "${OUT_DIR}"/kernel-uapi-headers.tar.gz "${DIST_DIR}"/ || abort "Failed to copy UAPI kernel headers tarball!"
	echo -e "\n\e[1;32m[✓] Built UAPI kernel headers! \e[0m"
}

# A function to modify LTO mode. [thin|full] ThinLTO, FullLTO.
lto() {
	if [[ ${COMPILER} == gcc ]]; then
		abort "LTO mode can only be modified with a clang-based COMPILER (clang, slim or xclang)!"
	fi
	if ! grep -qs "config LTO_CLANG_THIN" "${KDIR}/arch/Kconfig" "${KDIR}/init/Kconfig"; then
		abort "This kernel has no LTO_CLANG_THIN/LTO_CLANG_FULL options (older 5.4 trees use CONFIG_THINLTO)!"
	fi

	echo -e "\n\e[1;93m[*] Modifying LTO mode to ${1}! \e[0m"

	if [[ ${1} == "full" ]]; then
		"${KDIR}"/scripts/config --file "${KDIR}"/arch/arm64/configs/"${CONFIG}" \
			-e LTO_CLANG_FULL \
			-d LTO_CLANG_THIN || abort "Failed to modify LTO mode to ${1}"
	elif [[ ${1} == "thin" ]]; then
		"${KDIR}"/scripts/config --file "${KDIR}"/arch/arm64/configs/"${CONFIG}" \
			-d LTO_CLANG_FULL \
			-e LTO_CLANG_THIN || abort "Failed to modify LTO mode to ${1}"
	else
		abort "Failed to set LTO mode! Expected: 'full' or 'thin'"
	fi

	echo -e "\n\e[1;32m[✓] Modified LTO mode to ${1}! \e[0m"
}

# A function to create the vendor_dlkm image.
mk_dlkm_image() {
	local fk=()
	if [ "$(id -u)" -ne 0 ]; then
		if hash fakeroot 2>/dev/null; then
			fk=(fakeroot --)
		else
			echo -e "\e[1;93m[!] fakeroot not found: files in vendor_dlkm.img will keep your uid/gid (install 'fakeroot').\e[0m"
		fi
	fi

	dd if=/dev/zero of="${2}" bs=1M count=512 status=none || return 1
	"${fk[@]}" bash -c '
		set -e
		[ -n "$3" ] && export MKE2FS_CONFIG="$3"
		chown -R 0:0 "$1" 2>/dev/null || true
		mke2fs -F -t ext4 -b 4096 -I 256 -L vendor_dlkm -O ^has_journal \
			-E root_owner=0:0 -d "$1" "$2"
	' _ "${1}" "${2}" "${3:-}" || return 1
	e2fsck -fy "${2}" || true
	resize2fs -M "${2}" || return 1
}

# A sub-function to pack modules for vendor_ramdisk and vendor_dlkm.
pack_modules() {
	local MI="${OUT_DIR}/modules_inst"
	local RD="${ZIP_DIR}/vendor_ramdisk/lib/modules"
	local DL="${ZIP_DIR}/vendor_dlkm/lib/modules"
	local TEMP_DIR="${OUT_DIR}/vendor_dlkm_files"
	local MODULE_DIR="${TEMP_DIR}/lib/modules"
	local m path cfg dep mod_inst_path blk_re

	# vendor_ramdisk modules.
	echo -e "\n\e[1;93m[*] Copying ${#VENDOR_RAMDISK_MODULES[@]} specific modules to vendor_ramdisk! \e[0m"
	mkdir -p "${RD}" || abort "Failed to create vendor_ramdisk module directory!"
	for m in "${VENDOR_RAMDISK_MODULES[@]}"; do
		path=$(find "${MI}" -type f -name "${m}" -print -quit)
		if [ -n "${path}" ]; then
			cp "${path}" "${RD}"/ && echo -e "  \e[1;32m+ ${m}\e[0m"
		else
			echo -e "  \e[1;31m- Missing: ${m}\e[0m"
		fi
	done

	# vendor_dlkm configs.
	echo -e "\n\e[1;93m[*] Copying modules and configs to vendor_dlkm! \e[0m"
	mkdir -p "${DL}" || abort "Failed to create vendor_dlkm module directory!"
	for cfg in modules.alias modules.dep modules.softdep; do
		path=$(find "${MI}" -type f -name "${cfg}" -print -quit)
		if [ -n "${path}" ]; then
			cp -f "${path}" "${DL}"/ && echo -e "  \e[1;32m+ ${cfg}\e[0m"
		else
			echo -e "  \e[1;31m- Missing config: ${cfg}\e[0m"
		fi
	done

	dep=$(find "${MI}" -name modules.dep -print -quit)
	[ -n "${dep}" ] && mod_inst_path=$(dirname "${dep}")

	blk_re=$(
		IFS='|'
		echo "${BLOCKLIST_MODULES[*]}"
	)

	if [ -n "${mod_inst_path}" ] && [ -f "${mod_inst_path}/modules.order" ]; then
		sed 's/.*\///g' "${mod_inst_path}/modules.order" | sed 's/^wlan.ko$/qca_cld3_wlan.ko/g' >"${DL}/modules.load"
		sed -i -E "/^(${blk_re})\.ko$/d" "${DL}/modules.load"
		echo -e "  \e[1;32m+ modules.load\e[0m"
	else
		echo -e "  \e[1;31m- Missing modules.order (cannot create modules.load)\e[0m"
	fi

	# vendor_dlkm image.
	echo -e "\n\e[1;93m[*] Creating vendor_dlkm.img! \e[0m"
	rm -rf "${TEMP_DIR}"
	mkdir -p "${MODULE_DIR}" || abort "Failed to create vendor_dlkm staging directory!"
	find "${MI}" -type f -name "*.ko" -exec cp {} "${MODULE_DIR}"/ \;

	if [ -f "${MODULE_DIR}/wlan.ko" ]; then
		mv "${MODULE_DIR}/wlan.ko" "${MODULE_DIR}/qca_cld3_wlan.ko" &&
			echo -e "  \e[1;32m+ Renamed wlan.ko -> qca_cld3_wlan.ko\e[0m"
	else
		echo -e "  \e[1;35m~ wlan.ko not found, skipping rename\e[0m"
	fi

	# vendor_dlkm etc files.
	if [ -d "${DLKM_SRC}/etc" ]; then
		echo -e "  \e[1;32m+ etc/ from ${DLKM_SRC}/etc\e[0m"
		mkdir -p "${TEMP_DIR}/etc"
		cp -r "${DLKM_SRC}/etc/." "${TEMP_DIR}/etc/"
	elif [ -d "${ZIP_DIR}/vendor_dlkm/etc" ]; then
		echo -e "  \e[1;35m~ scripts/dlkm/etc missing, using AnyKernel3's vendor_dlkm/etc\e[0m"
		mkdir -p "${TEMP_DIR}/etc"
		cp -r "${ZIP_DIR}/vendor_dlkm/etc/." "${TEMP_DIR}/etc/"
	else
		echo -e "  \e[1;35m~ no vendor_dlkm /etc files found, image will only contain lib/modules\e[0m"
	fi
	# Update build date in build.prop.
	if [ -f "${TEMP_DIR}/etc/build.prop" ]; then
		sed -i \
			-e "s|^ro.vendor_dlkm.build.date=.*|ro.vendor_dlkm.build.date=$(date -u '+%a %b %d %H:%M:%S UTC %Y')|" \
			-e "s|^ro.vendor_dlkm.build.date.utc=.*|ro.vendor_dlkm.build.date.utc=$(date -u +%s)|" \
			"${TEMP_DIR}/etc/build.prop"
	fi
	if [ -d "${ZIP_DIR}/vendor_dlkm/lib" ]; then
		mkdir -p "${TEMP_DIR}/lib"
		cp -r "${ZIP_DIR}/vendor_dlkm/lib/"* "${TEMP_DIR}/lib/"
	fi
	rm -f "${TEMP_DIR}/lib/placeholder"

	# Fix module paths in modules.dep.
	if [ -f "${MODULE_DIR}/modules.dep" ]; then
		sed -i 's/wlan.ko/qca_cld3_wlan.ko/g' "${MODULE_DIR}/modules.dep"
		sed -i 's@\(^kernel/[^: ]*/\)\([^: ]*\.ko\)@/vendor/lib/modules/\2@g' "${MODULE_DIR}/modules.dep"
	fi

	# modules.blocklist.
	{
		echo "# The module will be loaded from the target RC after"
		echo "# cold boot calibration."
		echo "blocklist qca_cld3_wlan"
		for m in "${BLOCKLIST_MODULES[@]}"; do
			echo "blocklist ${m}"
		done
	} >"${MODULE_DIR}/modules.blocklist"
	echo -e "  \e[1;32m+ modules.blocklist\e[0m"

	# Create vendor_dlkm.img.
	local mke2fs_conf=""
	if [ -f "${DLKM_SRC}/mke2fs.conf" ]; then
		mke2fs_conf="${DLKM_SRC}/mke2fs.conf"
		echo -e "  \e[1;32m+ using ${mke2fs_conf}\e[0m"
	else
		echo -e "  \e[1;35m~ scripts/dlkm/mke2fs.conf missing, using the system default\e[0m"
	fi
	mk_dlkm_image "${TEMP_DIR}" "${ZIP_DIR}/vendor_dlkm.img" "${mke2fs_conf}" ||
		abort "Failed to create vendor_dlkm.img!"
	cp -p "${ZIP_DIR}/vendor_dlkm.img" "${DIST_DIR}"/ || abort "Failed to copy vendor_dlkm.img to ${DIST_DIR}!"

	rm -rf "${TEMP_DIR}" "${ZIP_DIR}/vendor_dlkm"
	echo -e "\n\e[1;32m[✓] Created vendor_dlkm.img! \e[0m"
}

# A sub-function to copy modules (in the given order) into a directory and write the modules.load file.
# usage: _stage_modules <dest dir> <modules.load path> <module>...
_stage_modules() {
	local dest="${1}" load="${2}" m
	shift 2
	: >"${load}" || return 1
	for m in "$@"; do
		if [ -n "${MOD_INDEX[${m}]:-}" ]; then
			cp -p "${MOD_INDEX[${m}]}" "${dest}"/ || return 1
			echo "${m}" >>"${load}"
		else
			echo -e "  \e[1;35m~ ${m} was not built, skipping\e[0m"
		fi
	done
}

# A sub-function to generate AOSP-compatible vendor_ramdisk fragment and vendor_dlkm modules.
# Only runs when CONFIG_MODULES=y.
_depmod() {
	local MI="${OUT_DIR}/modules_inst" ko file
	declare -A MOD_INDEX=()

	if ! grep -q '^CONFIG_MODULES=y$' "${OUT_DIR}/.config" 2>/dev/null; then
		echo -e "\n\e[1;35m[!] CONFIG_MODULES is not set, skipping depmod packaging.\e[0m"
		return 0
	fi
	[ -d "${MI}" ] || abort "${MI} not found! Run 'mod' first."

	for t in depmod cpio lz4 xz tar; do
		hash "${t}" 2>/dev/null || abort "${t} is not installed (needed for module packing)!"
	done

	if [[ ${TGI} == "1" ]]; then
		tg "*Generating AOSP-compatible archives for modules!*"
	fi

	# Index every built module by file name.
	while IFS= read -r -d '' ko; do
		MOD_INDEX["$(basename "${ko}")"]="${ko}"
	done < <(find "${MI}" -type f -name '*.ko' -print0)

	rm -rf "${DLKM_DEPMOD_DIR}" "${VNDR_DEPMOD_DIR}"
	mkdir -p "${DLKM_MODULES_DIR_FULL}" "${VNDR_MODULES_DIR_FULL}" "${ZIP_DIR}/config" "${ZIP_DIR}/modules" ||
		abort "Failed to create module packing directories!"

	echo -e "\n\e[1;93m[*] Copying modules by following modules.load! \e[0m"
	_stage_modules "${DLKM_MODULES_DIR_FULL}" "${DLKM_MODULES_DIR_FULL}/modules.load" "${VENDOR_DLKM_MODULES_LOAD[@]}" ||
		abort "Failed to stage vendor_dlkm modules!"
	_stage_modules "${VNDR_MODULES_DIR_FULL}" "${VNDR_MODULES_DIR_FULL}/modules.load" "${VENDOR_RAMDISK_MODULES_LOAD[@]}" ||
		abort "Failed to stage vendor_ramdisk modules!"
	echo -e "\n\e[1;32m[✓] Copied modules by following modules.load! \e[0m"

	echo -e "\n\e[1;93m[*] Generating fs_config and file_contexts for vendor_dlkm modules! \e[0m"
	cat <<EOF >"${ZIP_DIR}"/config/vendor_dlkm_fs_config || abort "Failed to generate vendor_dlkm_fs_config!"
/ 0 0 0755
vendor_dlkm/ 0 0 0755
vendor_dlkm/lost+found 0 0 0755
vendor_dlkm/etc 0 0 0755
vendor_dlkm/etc/NOTICE.xml.gz 0 0 0644
vendor_dlkm/etc/build.prop 0 0 0644
vendor_dlkm/etc/fs_config_dirs 0 0 0644
vendor_dlkm/etc/fs_config_files 0 0 0644
vendor_dlkm/lib 0 0 0755
vendor_dlkm/lib/modules 0 0 0755
EOF
	cat <<EOF >"${ZIP_DIR}"/config/vendor_dlkm_file_contexts || abort "Failed to generate vendor_dlkm_file_contexts!"
/ u:object_r:vendor_file:s0
/vendor_dlkm(/.*)? u:object_r:vendor_file:s0
/vendor_dlkm/etc(/.*)? u:object_r:vendor_configs_file:s0
EOF
	echo -e "\n\e[1;32m[✓] Generated fs_config and file_contexts for vendor_dlkm modules! \e[0m"

	echo -e "\n\e[1;93m[*] Performing depmod and creating a XZ-compressed tarball for vendor_dlkm modules! \e[0m"
	depmod -b "${DLKM_DEPMOD_DIR}" 0.0 || abort "Failed to run depmod for vendor_dlkm modules!"
	cp -p "${DLKM_DEPMOD_DIR}/${DEPMOD_DIR}"/modules.{alias,dep,softdep} "${DLKM_MODULES_DIR_FULL}"/ ||
		abort "Failed to copy modules.* configurations for vendor_dlkm modules!"
	# Append modules and modules.* configuration files to vendor_dlkm_fs_config.
	for file in "${DLKM_MODULES_DIR_FULL}"/*; do
		echo "vendor_dlkm/lib/modules/$(basename "${file}") 0 0 0644" >>"${ZIP_DIR}"/config/vendor_dlkm_fs_config ||
			abort "Failed to append modules configurations to vendor_dlkm_fs_config!"
	done
	sed -i -e 's|\([^: ]*lib/modules/[^: ]*\)|/\1|g' "${DLKM_MODULES_DIR_FULL}"/modules.dep ||
		abort "Failed to fix module paths in modules.dep for vendor_dlkm modules!"
	(
		set -o pipefail
		tar -cpf - -C "${DLKM_DEPMOD_DIR}/${DEPMOD_DIR}/vendor" lib/ | xz -9e -T0 >"${DIST_DIR}/dlkm.tar.xz"
	) || abort "Failed to create a XZ-compressed tarball for vendor_dlkm modules!"
	echo -e "\n\e[1;32m[✓] Performed depmod and created a XZ-compressed tarball for vendor_dlkm modules! \e[0m"

	echo -e "\n\e[1;93m[*] Performing depmod and creating a LZ4-compressed CPIO archive for vendor_ramdisk modules! \e[0m"
	depmod -b "${VNDR_DEPMOD_DIR}" 0.0 || abort "Failed to run depmod for vendor_ramdisk modules!"
	cp -p "${VNDR_DEPMOD_DIR}/${DEPMOD_DIR}"/modules.{alias,dep,softdep} "${VNDR_MODULES_DIR_FULL}"/ ||
		abort "Failed to copy modules.* configurations for vendor_ramdisk modules!"
	sed -i -e 's|\([^: ]*lib/modules/[^: ]*\)|/\1|g' "${VNDR_MODULES_DIR_FULL}"/modules.dep ||
		abort "Failed to fix module paths in modules.dep for vendor_ramdisk modules!"
	(
		set -o pipefail
		cd "${VNDR_DEPMOD_DIR}/${DEPMOD_DIR}" &&
			find lib | sort | cpio -o -H newc --quiet | lz4 -l -12 --favor-decSpeed >"${DIST_DIR}/dlkm.cpio.lz4"
	) || abort "Failed to create a LZ4-compressed CPIO archive for vendor_ramdisk modules!"
	echo -e "\n\e[1;32m[✓] Performed depmod and created a LZ4-compressed CPIO archive for vendor_ramdisk modules! \e[0m"

	cp -p "${DIST_DIR}"/dlkm.cpio.lz4 "${ZIP_DIR}"/modules/ ||
		abort "Failed to copy the vendor_ramdisk fragment to the AnyKernel3 directory!"
	cp -p "${DIST_DIR}"/dlkm.tar.xz "${ZIP_DIR}"/modules/ ||
		abort "Failed to copy the vendor_dlkm tarball to the AnyKernel3 directory!"

	if [[ ${PF_RD} == "1" ]]; then
		echo -e "\n\e[1;93m[*] Installing modules.load.recovery to the AnyKernel3 directory! \e[0m"
		printf '%s\n' "${VENDOR_RAMDISK_MODULES_LOAD[@]}" >"${ZIP_DIR}"/config/modules.load.recovery ||
			abort "Failed to install modules.load.recovery!"
		echo -e "\n\e[1;32m[✓] Installed modules.load.recovery! \e[0m"
	fi
}

# A function to build an AnyKernel3 zip.
mkzip() {
	if [[ ${TGI} == "1" ]]; then
		tg "*Building zip!*"
	fi
	echo -e "\n\e[1;93m[*] Building zip! \e[0m"

	[ -f "${DIST_DIR}/Image" ] || abort "Missing ${DIST_DIR}/Image! Run 'img' first."
	[ -f "${DIST_DIR}/dtb" ] || abort "Missing ${DIST_DIR}/dtb! Run 'img' or 'dtb' first."

	rm -rf "${ZIP_DIR}"
	cp -r "${AK3}" "${ZIP_DIR}" || abort "Failed to stage AnyKernel3 directory!"
	rm -rf "${ZIP_DIR}/.git"

	cp -p "${DIST_DIR}/Image" "${ZIP_DIR}"/ || abort "Failed to copy Image to AnyKernel3 directory!"
	cp -p "${DIST_DIR}/dtb" "${ZIP_DIR}"/ || abort "Failed to copy dtb to AnyKernel3 directory!"
	[ -f "${DIST_DIR}/dtb.img" ] && cp -p "${DIST_DIR}/dtb.img" "${ZIP_DIR}"/
	[ -f "${DIST_DIR}/dtbo.img" ] && cp -p "${DIST_DIR}/dtbo.img" "${ZIP_DIR}"/

	if grep -q '^CONFIG_MODULES=y$' "${OUT_DIR}/.config" 2>/dev/null; then
		[ -d "${OUT_DIR}/modules_inst" ] || mod
		for t in mke2fs e2fsck resize2fs; do
			hash "${t}" 2>/dev/null || abort "${t} is not installed (needed for vendor_dlkm.img)!"
		done
		pack_modules
		_depmod
	else
		echo -e "\n\e[1;35m[!] CONFIG_MODULES is not set, skipping all module logic.\e[0m"
		rm -rf "${ZIP_DIR}/vendor_dlkm" "${ZIP_DIR}/vendor_ramdisk" "${ZIP_DIR}/ramdisk"
		rm -f "${ZIP_DIR}/vendor_dlkm.img"
		rm -rf "${ZIP_DIR}/modules" "${ZIP_DIR}/config/vendor_dlkm_fs_config" "${ZIP_DIR}/config/vendor_dlkm_file_contexts" "${ZIP_DIR}/config/modules.load.recovery"
	fi

	cp "${OUT_DIR}/.config" "${ZIP_DIR}/defconfig" 2>/dev/null

	cd "${ZIP_DIR}" || abort "Failed to cd into AnyKernel3 directory!"
	zip -r9 "${DIST_DIR}/${zipn}.zip" . \
		-x ".git*" -x "*.zip" -x README.md -x changelog.txt \
		-x defconfig -x kernel-changelog.txt -x build.log ||
		abort "Failed to package and compress AnyKernel3 directory!"
	cd "${KDIR}" || abort "Failed to cd into root kernel directory!"
	echo -e "\n\e[1;32m[✓] Built zip: ${DIST_DIR}/${zipn}.zip \e[0m"

	if [[ ${TGI} == "1" ]]; then
		tgs "${DIST_DIR}/${zipn}.zip" "*#${kver} ${KBUILD_COMPILER_STRING}*"
	fi

	# Send changelog when SEND_CHANGELOG=1.
	if [[ ${SEND_CHANGELOG:-0} == "1" ]]; then
		mkchangelog
	fi
}

# A function to send HTML formatted message(s) via Telegram's BOT api.
tg_html() {
	local response plain
	response=$(curl -sS -X POST "https://api.telegram.org/bot${TOKEN}/sendMessage" \
		-d chat_id="${CHATID}" \
		-d parse_mode=HTML \
		-d disable_web_page_preview=true \
		--data-urlencode "text=$1")
	echo "${response}" | grep -q '"ok":true' && return 0

	plain=$(printf '%s' "$1" | sed -e 's/<[^>]*>//g' -e 's/&lt;/</g' -e 's/&gt;/>/g' -e 's/&amp;/\&/g')
	response=$(curl -sS -X POST "https://api.telegram.org/bot${TOKEN}/sendMessage" \
		-d chat_id="${CHATID}" \
		-d disable_web_page_preview=true \
		--data-urlencode "text=${plain}")
	if ! echo "${response}" | grep -q '"ok":true'; then
		local err
		err=$(echo "${response}" | sed -n 's/.*"description":"\([^"]*\)".*/\1/p')
		echo -e "\n\e[1;31m[✗] tg_html(): Failed to send message: ${err:-Unknown error}\e[0m" >&2
		return 1
	fi
}

# A function to generate a changelog and send it via Telegram.
# Covers the last CHANGELOG_DAYS days (default 5) and is sent as ONE message.
#
# One header ("Changelog"), then a flat bullet list:
#   1. EVERY merge: real merge commits plus any commit whose message says "merge"
#   2. For each top-level folder that changed (drivers/, fs/, net/, techpack/ ...) the
#      latest CHANGELOG_PER_FOLDER (default 4) commits that touched it. A commit that
#      touches several folders is filed under the one it changed the most.
#      Busiest folders come first, at most CHANGELOG_MAX_FOLDERS (default 8).
#
# Tunables (env):
#   CHANGELOG_DAYS=5   CHANGELOG_HEADER="Changelog"   CHANGELOG_TITLE="Nothing Phone 1 Kernel"
#   CHANGELOG_PER_FOLDER=4   CHANGELOG_MAX_FOLDERS=8   CHANGELOG_DEPTH=1 (2 = drivers/usb, ...)
#   CHANGELOG_N_MERGES=0 (0 = all)   CHANGELOG_HASH=1 (0 = hide the commit links)
#   CHANGELOG_MERGE=<regex> on the lowercased subject (default: the word "merge")
mkchangelog() {
	local days="${CHANGELOG_DAYS:-5}" header="${CHANGELOG_HEADER:-Changelog}"
	local title="${CHANGELOG_TITLE:-Nothing Phone 1 Kernel}"
	local per="${CHANGELOG_PER_FOLDER:-4}" maxf="${CHANGELOG_MAX_FOLDERS:-8}"
	local depth="${CHANGELOG_DEPTH:-1}" n_merges="${CHANGELOG_N_MERGES:-0}"
	local hashes="${CHANGELOG_HASH:-1}" mergere msg plain v

	if [ -z "${CHANGELOG_MERGE+x}" ]; then
		mergere='(^|[^a-z])merge[sd]?([^a-z]|$)'
	else mergere="${CHANGELOG_MERGE}"; fi

	[[ ${days} =~ ^[0-9]+$ ]] || days=5
	for v in per maxf depth n_merges; do
		[[ ${!v} =~ ^[0-9]+$ ]] || printf -v "${v}" '%s' 4
	done
	[ "${per}" -ge 1 ] || per=4
	[ "${depth}" -ge 1 ] || depth=1
	[ "${hashes}" = "0" ] || hashes=1
	plain="${DIST_DIR}/changelog.txt"

	if [ -z "$(git log -1 --since="${days} days ago" --pretty=%h 2>/dev/null)" ]; then
		echo -e "\n\e[1;35m[!] No commits in the last ${days} days, skipping changelog.\e[0m"
		return 0
	fi

	msg=$({
		# real merge commits (first-parent keeps a merged-in branch from flooding the list)
		git log --first-parent --since="${days} days ago" --pretty=format:'!F!%x09%h%x09%p%x09%s' 2>/dev/null
		echo
		# every other commit with the files it touched
		git log --no-merges --since="${days} days ago" --name-only --pretty=format:'@%h%x1f%p%x1f%s' 2>/dev/null
	} | awk -F'\t' \
		-v repo="${REPO_URL:-}" -v hashes="${hashes}" -v mre="${mergere}" \
		-v per="${per}" -v maxf="${maxf}" -v depth="${depth}" -v nmerge="${n_merges}" \
		-v h1="${header}" -v h2="${title} - $(date -u +%d/%m/%Y)" \
		-v plainfile="${plain}" -v lim=3800 '
		function esc(s) { gsub(/&/, "\\&amp;", s); gsub(/</, "\\&lt;", s); gsub(/>/, "\\&gt;", s); return s }
		function cap1(s) { return toupper(substr(s, 1, 1)) substr(s, 2) }
		function clip(s, n) { return (length(s) > n) ? substr(s, 1, n - 3) "..." : s }
		function lnk(x) { return (repo != "") ? "<a href=\"" repo "/commit/" x "\">" x "</a>" : "<code>" x "</code>" }
		function ismerge(s) { return (mre != "" && tolower(s) ~ mre) }
		function addmerge(h, s) {
			if (h in seen) return
			seen[h] = 1; nm++; mh[nm] = h; mt[nm] = cap1(clip(s, 110))
		}
		# File the commit under the folder it touched the most, keep the newest `per`.
		function finish(   d, best, bc) {
			if (hash == "") return
			if (par != "") {
				if (ismerge(subj)) addmerge(hash, subj)
				else {
					best = ""; bc = 0
					for (d in fc) if (fc[d] > bc || (fc[d] == bc && d < best)) { best = d; bc = fc[d] }
					if (best == "") best = "(root)"
					if (!(best in cnt)) { nd++; dn[nd] = best }
					cnt[best]++
					if (cnt[best] <= per) { ne[best]++; eh[best, ne[best]] = hash; et[best, ne[best]] = cap1(clip(subj, 90)) }
				}
			}
			split("", fc); hash = ""
		}
		function addline(hash, text,   pl, hl) {
			pl = "• " ((hashes) ? hash " " : "") text
			if (vlen + 1 + length(pl) > lim) return 0
			hl = "• " ((hashes) ? lnk(hash) " " : "") esc(text)
			msg = msg "\n" hl; plain = plain "\n" pl; vlen += 1 + length(pl); shown++
			return 1
		}
		$1 == "!F!" { if (index($3, " ") || ismerge($4)) addmerge($2, $4); next }
		/^@/ { finish(); split(substr($0, 2), a, "\037"); hash = a[1]; par = a[2]; subj = a[3]; next }
		NF == 0 { next }
		hash != "" {
			n = split($0, parts, "/")
			d = (n == 1) ? "(root)" : parts[1]
			for (i = 2; i <= depth && i < n; i++) d = d "/" parts[i]
			fc[d]++
			next
		}
		END {
			finish()
			msg = "<b>" esc(h1) "</b>\n" esc(h2) "\n"
			plain = h1 "\n" h2 "\n"; vlen = length(plain); shown = 0; full = 0

			for (i = 1; i <= nm && (nmerge == 0 || i <= nmerge) && !full; i++)
				if (!addline(mh[i], mt[i])) full = 1

			for (f = 1; f <= maxf && !full; f++) {      # busiest folders first
				best = 0
				for (i = 1; i <= nd; i++) {
					if (used[i]) continue
					if (best == 0 || cnt[dn[i]] > cnt[dn[best]]) best = i
				}
				if (best == 0) break
				used[best] = 1; k = dn[best]
				for (j = 1; j <= ne[k] && !full; j++)
					if (!addline(eh[k, j], et[k, j])) full = 1
			}
			if (shown == 0) { msg = msg "\nNo notable changes."; plain = plain "\nNo notable changes." }
			print plain > plainfile
			printf "%s", msg
		}')

	[ -n "${msg}" ] || return 0
	echo -e "\n\e[1;32m[✓] Generated changelog: \e[0m"
	cat "${plain}"

	if [[ ${TGI} == "1" ]]; then
		tg_html "${msg}"
	fi
}

# A function to build specific objects.
obj() {
	mkcfg
	echo -e "\n\e[1;93m[*] Building ${1}! \e[0m"
	make -j"$PROCS" "${MAKE[@]}" "${1}" || abort "Failed to build specific objects!"
	echo -e "\n\e[1;32m[✓] Built ${1}! \e[0m"
}

# A function to build external modules.
extmod() {
	mkcfg
	echo -e "\n\e[1;93m[*] Building ${1} as an external module! \e[0m"
	make -j"$PROCS" "${MAKE[@]}" modules_prepare || abort "Failed to set up build for external modules!"
	make -j"$PROCS" "${MAKE[@]}" M="${1}" modules || abort "Failed to build external modules!"
	echo -e "\n\e[1;32m[✓] Built ${1} as an external module! \e[0m"
}

# A function to uprev localversion in defconfig.
upr() {
	echo -e "\n\e[1;93m[*] Bumping localversion to -${KERNEL_NAME}-${1}! \e[0m"
	"${KDIR}"/scripts/config --file "${KDIR}"/arch/arm64/configs/"${CONFIG}" --set-str CONFIG_LOCALVERSION "-${KERNEL_NAME}-${1}" || abort "Failed to uprev localversion!"
	rgn
	echo -e "\n\e[1;32m[✓] Bumped localversion to -${KERNEL_NAME}-${1}! \e[0m"
}

# A function to showcase the options provided for args-based usage.
helpmenu() {
	echo -e "\n\e[1m
usage: bash $0 <arg>

example: bash $0 mcfg
example: bash $0 img
example: bash $0 img mkzip
example: COMPILER=gcc bash $0 img mkzip
example: COMPILER=slim SLIM_LLVM_VERSION=latest bash $0 img mkzip
example: COMPILER=xclang bash $0 img mkzip
example: bash $0 --obj=drivers/android/binder.o
example: bash $0 --obj=kernel/sched/
example: bash $0 --extmod=path/to/modulesource
example: bash $0 --upr=r16
example: bash $0 --lto=thin

	 mcfg   Runs make menuconfig
	 img    Builds Kernel (Image + dtb + dtbo.img)
	 dtb    Builds dtb(o).img
	 mod    Builds + installs kernel modules
	 hdr    Builds kernel UAPI headers
	 --lto  Modify LTO mode
	 mkzip  Builds anykernel3 zip
	 --obj  Builds specific driver/subsystem
	 --extmod Builds external modules
	 rgn    Regenerates defconfig
	 --upr  Uprevs kernel version in defconfig
	 clean  Removes the out directory

env: COMPILER=clang|slim|xclang|gcc  SLIM_LLVM_VERSION  USE_CCACHE=1  BUILD_TAG  RELEASE=1  CI=1
     SEND_CHANGELOG=1  CHANGELOG_DAYS=5  CHANGELOG_HEADER  CHANGELOG_TITLE  CHANGELOG_HASH=1
     CHANGELOG_PER_FOLDER=4  CHANGELOG_MAX_FOLDERS=8  CHANGELOG_DEPTH=1  CHANGELOG_N_MERGES=0  CHANGELOG_MERGE
     TOKEN/CHATID (or TELEGRAM_BOT_TOKEN/TELEGRAM_CHAT_ID)  AK3_URL  AK3_BRANCH  TC_DIR
     KBUILD_BUILD_USER  KBUILD_BUILD_HOST  AUTO_BUILD_IDENTITY=1 (commit hash / branch)
\e[0m"
}

# A function to ask for input in menu mode.
ask() {
	ANSWER=$(dialog --inputbox "$1" 10 50 2>&1 >/dev/tty)
	clear >/dev/tty
	[ -n "${ANSWER}" ] || abort "No input detected!"
}

# A function to setup menu-based usage.
ndialog() {
	hash dialog 2>/dev/null || abort "Failed to find dialog! Install it or pass arguments (see: bash $0 help)."
	local choice a1
	while true; do
		choice=$(dialog --clear \
			--backtitle "Yet Another Kernel Builder" \
			--title "YAKB v2.0 - ${KERNEL_NAME} (${COMPILER})" \
			--menu "Choose one of the following options: " 20 50 13 \
			1 "Build kernel" \
			2 "Build DTBs" \
			3 "Build modules" \
			4 "Build UAPI kernel headers" \
			5 "Modify LTO mode" \
			6 "Open menuconfig" \
			7 "Regenerate defconfig" \
			8 "Uprev localversion" \
			9 "Build AnyKernel3 zip" \
			10 "Build a specific object" \
			11 "Build an external module" \
			12 "Clean + build kernel" \
			13 "Exit" \
			2>&1 >/dev/tty) || {
			clear
			exit 0
		}
		clear
		case "${choice}" in
		1) img ;;
		2) dtb ;;
		3) mod ;;
		4) hdr ;;
		5)
			ask "Enter LTO mode (thin|full): "
			lto "${ANSWER}"
			;;
		6) mcfg ;;
		7) rgn ;;
		8)
			ask "Enter version number: "
			upr "${ANSWER}"
			;;
		9) mkzip ;;
		10)
			ask "Enter object path: "
			obj "${ANSWER}"
			;;
		11)
			ask "Enter module source path: "
			extmod "${ANSWER}"
			;;
		12)
			clean
			img
			;;
		13)
			echo -e "\n\e[1m Exiting YAKB...\e[0m"
			sleep 1
			exit 0
			;;
		esac
		echo -ne "\e[1mPress enter to continue or 0 to exit! \e[0m"
		read -r a1
		if [ "${a1}" == "0" ]; then
			exit 0
		fi
		clear
	done
}

if [ "${CI}" == 1 ]; then
	upr "${VERSION}"
fi

if [[ -z $* ]]; then
	ndialog
fi

for arg in "$@"; do
	case "${arg}" in
	"mcfg")
		mcfg
		;;
	"img")
		img
		;;
	"dtb")
		dtb
		;;
	"mod")
		mod
		;;
	"hdr")
		hdr
		;;
	"--lto="*)
		ltom="${arg#*=}"
		if [[ -z ${ltom} ]]; then
			echo "Use --lto=(thin|full)"
			exit 1
		else
			lto "${ltom}"
		fi
		;;
	"mkzip")
		mkzip
		;;
	"--obj="*)
		object="${arg#*=}"
		if [[ -z ${object} ]]; then
			echo "Use --obj=filename.o"
			exit 1
		else
			obj "${object}"
		fi
		;;
	"--extmod="*)
		module="${arg#*=}"
		if [[ -z ${module} ]]; then
			echo "Use --extmod=/path/to/modulesource"
			exit 1
		else
			extmod "${module}"
		fi
		;;
	"rgn")
		rgn
		;;
	"--upr="*)
		vers="${arg#*=}"
		if [[ -z ${vers} ]]; then
			echo "Use --upr=version"
			exit 1
		else
			upr "${vers}"
		fi
		;;
	"clean")
		clean
		;;
	"help")
		helpmenu
		exit 1
		;;
	*)
		helpmenu
		exit 1
		;;
	esac
done