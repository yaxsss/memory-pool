#!/usr/bin/env bash
# 约 1 分钟可录：先 new 再 pool，读 wall_ms / throughput / peak_rss_kb。
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
BIN="${ROOT}/build"
if [[ ! -x "${BIN}/order_book_sim" ]]; then
  echo "build first: cmake --build build --target order_book_sim rtos_task_queue" >&2
  exit 1
fi

echo "========== order_book_sim  (1e6 ops, 50k live) =========="
echo "----- mode=new -----"
"${BIN}/order_book_sim" --mode new --ops 1000000 --live 50000
echo
echo "----- mode=pool (ThreadCachePool) -----"
"${BIN}/order_book_sim" --mode pool --ops 1000000 --live 50000
echo
echo "========== rtos_task_queue (5e5 ops, 256 ready) =========="
echo "----- mode=new -----"
"${BIN}/rtos_task_queue" --mode new --ops 500000 --live 256
echo
echo "----- mode=pool (ThreadCachePool) -----"
"${BIN}/rtos_task_queue" --mode pool --ops 500000 --live 256
