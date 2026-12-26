#!/usr/bin/env bash
# Tekrarlanabilir R6 deney çalıştırma betiği (D1-D5 x 3 sıralı tekrar x 60 sn)
set -uo pipefail
REPO_ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
cd "$REPO_ROOT"

OUT_DIR="results/r6"
RAW_DIR="$OUT_DIR/raw"
mkdir -p "$RAW_DIR" "$OUT_DIR/charts"

echo "=== Building R6 optimized release binary ==="
rm -f uretici_tuketici
make CC=gcc all || exit 1

ENV_FILE="$OUT_DIR/experiment_environment.txt"
{
    echo "=== R6 EXPERIMENT ENVIRONMENT ==="
    echo "Timestamp (UTC): $(date -u +%Y-%m-%dT%H:%M:%SZ)"
    echo "Timestamp (Local): $(date +%Y-%m-%dT%H:%M:%S%z)"
    echo "Repository: $(pwd)"
    echo "Git Branch: $(git rev-parse --abbrev-ref HEAD)"
    echo "Git HEAD: $(git rev-parse HEAD)"
    echo ""
    echo "=== OS & KERNEL ==="
    uname -a
    cat /etc/os-release
    echo ""
    echo "=== CPU ==="
    lscpu
    echo ""
    echo "=== MEMORY ==="
    free -h
    echo ""
    echo "=== COMPILER & BUILD FLAGS ==="
    gcc --version
    echo "Build Command: gcc -std=c11 -Wall -Wextra -Wpedantic -Werror -O2 -pthread src/main.c src/buffer.c src/config.c src/producer.c src/consumer.c src/deadlock.c src/deadlock_monitor.c src/metrics.c src/common/utils.c -o uretici_tuketici"
    echo ""
    echo "=== BINARY SHA-256 ==="
    sha256sum uretici_tuketici
    echo ""
    echo "=== SOURCE SHA-256 ==="
    sha256sum src/*.c src/*.h src/common/*.c src/common/*.h | sort -k2
    echo ""
    echo "=== CONFIG SHA-256 (PRE-RUN) ==="
    sha256sum configs/D1.cfg configs/D2.cfg configs/D3.cfg configs/D4.cfg configs/D5.cfg
} > "$ENV_FILE"

sha256sum configs/D1.cfg configs/D2.cfg configs/D3.cfg configs/D4.cfg configs/D5.cfg > /tmp/r6_cfg_pre.sha256

echo "=== Running 15 sequential 60s R6 experiments (D1-D5 x 3) ==="
for cfg in D1 D2 D3 D4 D5; do
    for run in 1 2 3; do
        log_file="$RAW_DIR/${cfg}_run${run}.log"
        meta_file="$RAW_DIR/${cfg}_run${run}.meta"
        start_utc="$(date -u +%Y-%m-%dT%H:%M:%SZ)"
        timeout 90s ./uretici_tuketici "configs/${cfg}.cfg" -s > "$log_file" 2>&1
        rc=$?
        end_utc="$(date -u +%Y-%m-%dT%H:%M:%SZ)"
        {
            echo "scenario=$cfg"
            echo "run=$run"
            echo "config=configs/${cfg}.cfg"
            echo "start_utc=$start_utc"
            echo "end_utc=$end_utc"
            echo "exit_code=$rc"
        } > "$meta_file"
        korunum="$(grep -E '^oge_korunumu=' "$log_file" | tail -n 1 || echo 'oge_korunumu=MISSING')"
        tp="$(grep -E '^throughput_oge_sn=' "$log_file" | tail -n 1 || echo 'throughput_oge_sn=MISSING')"
        dl="$(grep -E '^deadlock_sayisi=' "$log_file" | tail -n 1 || echo 'deadlock_sayisi=MISSING')"
        bl="$(grep -E '^toplam_bloke_ms=' "$log_file" | tail -n 1 || echo 'toplam_bloke_ms=MISSING')"
        echo "DONE ${cfg}_run${run}: rc=${rc} ${tp} ${bl} ${dl} ${korunum}"
    done
done

echo "" >> "$ENV_FILE"
echo "=== CONFIG SHA-256 (POST-RUN VERIFICATION) ===" >> "$ENV_FILE"
sha256sum -c /tmp/r6_cfg_pre.sha256 >> "$ENV_FILE" 2>&1
cfg_check=$?
rm -f /tmp/r6_cfg_pre.sha256
echo "CONFIG_HASH_VERIFY_RC=$cfg_check"
echo "ALL_15_R6_EXPERIMENTS_COMPLETE"
