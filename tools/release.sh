#!/usr/bin/env bash
# 本地一键产出可发布的 .bin（与 CI 走同一条构建/校验路径）。
#
# 用法:
#   bash tools/release.sh                 # 构建 + 校验，产物在 build/
#   bash tools/release.sh --tag v0.2.0    # 构建通过后打 tag 并推送，由 CI 发布正式 Release
#
# 产物:
#   build/FoloToy-AI-Passport-full.bin   完整镜像，烧录 0x0（首次安装/整片重刷）
#   build/passport-os.bin                应用镜像，烧录 0x10000（保留资料升级）
#   build/SHA256.txt                     两个镜像的校验值
set -euo pipefail

repo_root="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)"
cd "${repo_root}"

tag=""
while [[ $# -gt 0 ]]; do
    case "$1" in
        --tag) tag="${2:-}"; shift 2 ;;
        *) echo "Usage: $0 [--tag vX.Y.Z]" >&2; exit 2 ;;
    esac
done

# 版本号以 CMakeLists.txt 的 PROJECT_VER 为唯一来源。
project_ver="$(sed -n 's/^set(PROJECT_VER "\(.*\)")$/\1/p' CMakeLists.txt | head -1)"
echo "==> 固件版本: ${project_ver:-unknown}"

if ! command -v idf.py >/dev/null 2>&1; then
    echo "ERROR: 找不到 idf.py，请先激活 ESP-IDF 5.5.x 环境。" >&2
    exit 1
fi

# validate.sh --firmware 会做发布配置构建、merge-bin、布局/SRAM 校验，
# 并把两个镜像复制到 build/。
bash tools/validate.sh --firmware

( cd build && sha256sum FoloToy-AI-Passport-full.bin passport-os.bin > SHA256.txt )

echo
echo "==> 产物"
ls -l build/FoloToy-AI-Passport-full.bin build/passport-os.bin
cat build/SHA256.txt
echo
echo "烧录地址: full.bin -> 0x0 ；passport-os.bin -> 0x10000"

if [[ -n "${tag}" ]]; then
    if [[ -n "$(git status --porcelain)" ]]; then
        echo "ERROR: 工作区有未提交改动，先提交再打 tag。" >&2
        exit 1
    fi
    git tag -a "${tag}" -m "${tag}"
    git push origin "${tag}"
    echo "==> 已推送 tag ${tag}，CI 将构建并创建正式 Release。"
fi
