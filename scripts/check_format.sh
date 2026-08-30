#!/usr/bin/env bash
# 对本仓库自有 C++ 源做 clang-format 检查（不改第三方 / 构建目录）。
set -euo pipefail

root="$(cd "$(dirname "$0")/.." && pwd)"
cd "$root"

if ! command -v clang-format >/dev/null 2>&1; then
    echo "clang-format not found" >&2
    exit 1
fi

mapfile -t files < <(git ls-files '*.h' '*.hpp' '*.hh' '*.cpp' '*.cc' '*.cxx')
if [[ ${#files[@]} -eq 0 ]]; then
    echo "no C++ sources tracked"
    exit 0
fi

mode="${1:-check}"
if [[ "$mode" == "fix" ]]; then
    clang-format -i "${files[@]}"
    echo "formatted ${#files[@]} files"
    exit 0
fi

clang-format --dry-run --Werror "${files[@]}"
echo "clang-format ok (${#files[@]} files)"
