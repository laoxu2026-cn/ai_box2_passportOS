#!/usr/bin/env bash
# 用时间戳打 tag，让 CI 构建并创建一个独立 Release（不覆盖历史版本）。
#
# 用法:
#   bash tools/tag_release.sh              # tag = 当前本地时间 YYYYMMDDHHMM
#   bash tools/tag_release.sh 202612111745 # 指定时间戳
#
# 规则:
#   * tag 名就是 `date +%Y%m%d%H%M`（如 202612111745），每个 tag 一个 Release。
#   * 绝不删除或移动已有 tag / Release。
#   * 仓库里 `.github/workflows/build-firmware.yml` 的 release job 只在
#     ref_type==tag 时创建 Release，资产为 os.bin (0x0) 与 app.bin (0x10000)。
#   * 本机 git push 到 github.com 不稳定时，可用 API 模式：
#       TAG_API=1 bash tools/tag_release.sh
#     需要环境变量 GH_TOKEN。
set -euo pipefail

repo_root="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)"
cd "${repo_root}"

tag="${1:-$(date +%Y%m%d%H%M)}"
if ! [[ "$tag" =~ ^[0-9]{12}$ ]]; then
    echo "ERROR: tag 必须是 12 位时间戳 YYYYMMDDHHMM，收到 '$tag'" >&2
    exit 2
fi

# 只允许给提交打 tag，工作区必须干净，避免 Release 与源码不一致。
if [[ -n "$(git status --porcelain)" ]]; then
    echo "ERROR: 工作区有未提交改动，先提交再打 tag。" >&2
    exit 1
fi
if git rev-parse -q --verify "refs/tags/${tag}" >/dev/null; then
    echo "ERROR: tag ${tag} 已存在；tag 不覆盖，请换一个时间。" >&2
    exit 1
fi

sha="$(git rev-parse HEAD)"
branch="$(git rev-parse --abbrev-ref HEAD)"
echo "==> tag=${tag} branch=${branch} commit=${sha:0:7}"

if [[ "${TAG_API:-0}" == "1" ]]; then
    : "${GH_TOKEN:?TAG_API=1 需要 GH_TOKEN}"
    remote="$(git config --get remote.origin.url)"
    slug="$(printf '%s' "$remote" | sed -E 's#.*github\.com[:/]([^/]+/[^/.]+)(\.git)?#\1#')"
    GH_TOKEN="$GH_TOKEN" SLUG="$slug" TAG="$tag" SHA="$sha" python3 - <<'PY'
import json, os, urllib.request

def api(path, data=None, method='GET'):
    req = urllib.request.Request(
        f"https://api.github.com/repos/{os.environ['SLUG']}/{path}",
        data=json.dumps(data).encode() if data is not None else None, method=method,
        headers={'Authorization': f"Bearer {os.environ['GH_TOKEN']}",
                 'Accept': 'application/vnd.github+json',
                 'Content-Type': 'application/json'})
    with urllib.request.urlopen(req, timeout=60) as r:
        return json.loads(r.read() or b'{}')

tag, sha = os.environ['TAG'], os.environ['SHA']
obj = api('git/tags', {'tag': tag, 'message': f'release {tag}',
                       'object': sha, 'type': 'commit'}, 'POST')
try:
    api('git/refs', {'ref': f'refs/tags/{tag}', 'sha': obj['sha']}, 'POST')
except urllib.error.HTTPError as e:
    raise SystemExit(f"create tag failed: {e.code} {e.read().decode()[:200]}")
print(f"pushed tag {tag} (object {obj['sha'][:7]}) via API")
PY
else
    git tag -a "${tag}" -m "release ${tag}"
    git -c http.version=HTTP/1.1 push origin "${tag}"
fi

echo "==> CI 将构建 ${tag} 并创建独立 Release（os.bin / app.bin）"
