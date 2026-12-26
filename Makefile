CC ?= gcc
CFLAGS_STRICT := -std=c11 -Wall -Wextra -Wpedantic -Werror -O2
CFLAGS_SAN    := -std=c11 -Wall -Wextra -Wpedantic -Werror -O1 -g -fno-omit-frame-pointer
CFLAGS_DBG    := -std=c11 -Wall -Wextra -Wpedantic -Werror -O0 -g
LDFLAGS       := -pthread

BUILD_DIR := build
BIN       := uretici_tuketici

APP_SRCS := \
	src/main.c \
	src/buffer.c \
	src/config.c \
	src/producer.c \
	src/consumer.c \
	src/deadlock.c \
	src/deadlock_monitor.c \
	src/metrics.c \
	src/common/utils.c

APP_HDRS := \
	src/buffer.h \
	src/config.h \
	src/deadlock.h \
	src/deadlock_monitor.h \
	src/metrics.h \
	src/thread_ortak.h \
	src/common/utils.h

TEST_BUFFER_SRCS   := test/test_buffer.c src/buffer.c src/common/utils.c
TEST_THREADS_SRCS  := test/test_threads.c src/buffer.c src/producer.c src/consumer.c src/metrics.c src/common/utils.c
TEST_KISI3_SRCS    := tests/test_kisi3.c src/common/utils.c src/metrics.c
TEST_CONFIG_SRCS   := tests/test_config_neg.c src/config.c
TEST_DEADLOCK_SRCS := tests/test_deadlock.c src/buffer.c src/deadlock.c src/deadlock_monitor.c src/common/utils.c
TEST_R6_SRCS       := tests/test_r6_metrics_analysis.c src/buffer.c src/producer.c src/consumer.c src/deadlock.c src/deadlock_monitor.c src/metrics.c src/common/utils.c

.PHONY: all test test-buffer test-threads test-kisi3 test-config test-deadlock test-r6 \
        test-asan test-tsan test-valgrind test-helgrind smoke clean

all: $(BIN)

$(BUILD_DIR):
	mkdir -p $(BUILD_DIR)

$(BIN): $(APP_SRCS) $(APP_HDRS)
	$(CC) $(CFLAGS_STRICT) $(LDFLAGS) $(APP_SRCS) -o $@

$(BUILD_DIR)/test_buffer: $(TEST_BUFFER_SRCS) $(APP_HDRS) | $(BUILD_DIR)
	$(CC) $(CFLAGS_STRICT) $(LDFLAGS) $(TEST_BUFFER_SRCS) -o $@

$(BUILD_DIR)/test_threads: $(TEST_THREADS_SRCS) $(APP_HDRS) | $(BUILD_DIR)
	$(CC) $(CFLAGS_STRICT) $(LDFLAGS) $(TEST_THREADS_SRCS) -o $@

$(BUILD_DIR)/test_kisi3: $(TEST_KISI3_SRCS) src/common/utils.h src/metrics.h | $(BUILD_DIR)
	$(CC) $(CFLAGS_STRICT) $(LDFLAGS) $(TEST_KISI3_SRCS) -o $@

$(BUILD_DIR)/test_config_neg: $(TEST_CONFIG_SRCS) src/config.h | $(BUILD_DIR)
	$(CC) $(CFLAGS_STRICT) $(LDFLAGS) $(TEST_CONFIG_SRCS) -o $@

$(BUILD_DIR)/test_deadlock: $(TEST_DEADLOCK_SRCS) $(APP_HDRS) | $(BUILD_DIR)
	$(CC) $(CFLAGS_STRICT) $(LDFLAGS) $(TEST_DEADLOCK_SRCS) -o $@

$(BUILD_DIR)/test_r6: $(TEST_R6_SRCS) $(APP_HDRS) | $(BUILD_DIR)
	$(CC) $(CFLAGS_STRICT) $(LDFLAGS) $(TEST_R6_SRCS) -o $@

test-buffer: $(BUILD_DIR)/test_buffer
	timeout 15s ./$(BUILD_DIR)/test_buffer

test-threads: $(BUILD_DIR)/test_threads
	timeout 20s ./$(BUILD_DIR)/test_threads

test-kisi3: $(BUILD_DIR)/test_kisi3
	timeout 15s ./$(BUILD_DIR)/test_kisi3

test-config: $(BUILD_DIR)/test_config_neg
	timeout 10s ./$(BUILD_DIR)/test_config_neg

test-deadlock: $(BUILD_DIR)/test_deadlock
	timeout 15s ./$(BUILD_DIR)/test_deadlock

test-r6: $(BUILD_DIR)/test_r6
	timeout 20s ./$(BUILD_DIR)/test_r6

test: $(BIN) test-buffer test-threads test-kisi3 test-config test-deadlock test-r6

test-asan: | $(BUILD_DIR)
	$(CC) $(CFLAGS_SAN) -fsanitize=address,undefined $(LDFLAGS) $(APP_SRCS) -o $(BUILD_DIR)/$(BIN)_asan
	$(CC) $(CFLAGS_SAN) -fsanitize=address,undefined $(LDFLAGS) $(TEST_BUFFER_SRCS) -o $(BUILD_DIR)/test_buffer_asan
	$(CC) $(CFLAGS_SAN) -fsanitize=address,undefined $(LDFLAGS) $(TEST_THREADS_SRCS) -o $(BUILD_DIR)/test_threads_asan
	$(CC) $(CFLAGS_SAN) -fsanitize=address,undefined $(LDFLAGS) $(TEST_KISI3_SRCS) -o $(BUILD_DIR)/test_kisi3_asan
	$(CC) $(CFLAGS_SAN) -fsanitize=address,undefined $(LDFLAGS) $(TEST_CONFIG_SRCS) -o $(BUILD_DIR)/test_config_asan
	$(CC) $(CFLAGS_SAN) -fsanitize=address,undefined $(LDFLAGS) $(TEST_DEADLOCK_SRCS) -o $(BUILD_DIR)/test_deadlock_asan
	$(CC) $(CFLAGS_SAN) -fsanitize=address,undefined $(LDFLAGS) $(TEST_R6_SRCS) -o $(BUILD_DIR)/test_r6_asan
	timeout 20s ./$(BUILD_DIR)/test_buffer_asan
	timeout 25s ./$(BUILD_DIR)/test_threads_asan
	timeout 20s ./$(BUILD_DIR)/test_kisi3_asan
	timeout 15s ./$(BUILD_DIR)/test_config_asan
	timeout 20s ./$(BUILD_DIR)/test_deadlock_asan
	timeout 25s ./$(BUILD_DIR)/test_r6_asan

test-tsan: | $(BUILD_DIR)
	$(CC) $(CFLAGS_SAN) -fsanitize=thread $(LDFLAGS) $(APP_SRCS) -o $(BUILD_DIR)/$(BIN)_tsan
	$(CC) $(CFLAGS_SAN) -fsanitize=thread $(LDFLAGS) $(TEST_BUFFER_SRCS) -o $(BUILD_DIR)/test_buffer_tsan
	$(CC) $(CFLAGS_SAN) -fsanitize=thread $(LDFLAGS) $(TEST_THREADS_SRCS) -o $(BUILD_DIR)/test_threads_tsan
	$(CC) $(CFLAGS_SAN) -fsanitize=thread $(LDFLAGS) $(TEST_KISI3_SRCS) -o $(BUILD_DIR)/test_kisi3_tsan
	$(CC) $(CFLAGS_SAN) -fsanitize=thread $(LDFLAGS) $(TEST_DEADLOCK_SRCS) -o $(BUILD_DIR)/test_deadlock_tsan
	$(CC) $(CFLAGS_SAN) -fsanitize=thread $(LDFLAGS) $(TEST_R6_SRCS) -o $(BUILD_DIR)/test_r6_tsan
	timeout 30s ./$(BUILD_DIR)/test_buffer_tsan
	timeout 35s ./$(BUILD_DIR)/test_threads_tsan
	timeout 25s ./$(BUILD_DIR)/test_kisi3_tsan
	timeout 25s ./$(BUILD_DIR)/test_deadlock_tsan
	timeout 30s ./$(BUILD_DIR)/test_r6_tsan

test-valgrind: | $(BUILD_DIR)
	$(CC) $(CFLAGS_DBG) $(LDFLAGS) $(APP_SRCS) -o $(BUILD_DIR)/$(BIN)_dbg
	$(CC) $(CFLAGS_DBG) $(LDFLAGS) $(TEST_BUFFER_SRCS) -o $(BUILD_DIR)/test_buffer_dbg
	$(CC) $(CFLAGS_DBG) $(LDFLAGS) $(TEST_THREADS_SRCS) -o $(BUILD_DIR)/test_threads_dbg
	$(CC) $(CFLAGS_DBG) $(LDFLAGS) $(TEST_KISI3_SRCS) -o $(BUILD_DIR)/test_kisi3_dbg
	$(CC) $(CFLAGS_DBG) $(LDFLAGS) $(TEST_CONFIG_SRCS) -o $(BUILD_DIR)/test_config_dbg
	$(CC) $(CFLAGS_DBG) $(LDFLAGS) $(TEST_DEADLOCK_SRCS) -o $(BUILD_DIR)/test_deadlock_dbg
	$(CC) $(CFLAGS_DBG) $(LDFLAGS) $(TEST_R6_SRCS) -o $(BUILD_DIR)/test_r6_dbg
	timeout 45s valgrind --tool=memcheck --leak-check=full --show-leak-kinds=all --error-exitcode=1 ./$(BUILD_DIR)/test_buffer_dbg
	timeout 60s valgrind --tool=memcheck --leak-check=full --show-leak-kinds=all --error-exitcode=1 ./$(BUILD_DIR)/test_threads_dbg
	timeout 45s valgrind --tool=memcheck --leak-check=full --show-leak-kinds=all --error-exitcode=1 ./$(BUILD_DIR)/test_kisi3_dbg
	timeout 30s valgrind --tool=memcheck --leak-check=full --show-leak-kinds=all --error-exitcode=1 ./$(BUILD_DIR)/test_config_dbg
	timeout 45s valgrind --tool=memcheck --leak-check=full --show-leak-kinds=all --error-exitcode=1 ./$(BUILD_DIR)/test_deadlock_dbg
	timeout 45s valgrind --tool=memcheck --leak-check=full --show-leak-kinds=all --error-exitcode=1 ./$(BUILD_DIR)/test_r6_dbg

test-helgrind: | $(BUILD_DIR)
	$(CC) $(CFLAGS_DBG) $(LDFLAGS) $(TEST_BUFFER_SRCS) -o $(BUILD_DIR)/test_buffer_dbg
	$(CC) $(CFLAGS_DBG) $(LDFLAGS) $(TEST_KISI3_SRCS) -o $(BUILD_DIR)/test_kisi3_dbg
	$(CC) $(CFLAGS_DBG) $(LDFLAGS) $(TEST_DEADLOCK_SRCS) -o $(BUILD_DIR)/test_deadlock_dbg
	$(CC) $(CFLAGS_DBG) $(LDFLAGS) $(TEST_R6_SRCS) -o $(BUILD_DIR)/test_r6_dbg
	timeout 60s valgrind --tool=helgrind --error-exitcode=1 ./$(BUILD_DIR)/test_buffer_dbg
	timeout 60s valgrind --tool=helgrind --error-exitcode=1 ./$(BUILD_DIR)/test_kisi3_dbg
	timeout 60s valgrind --tool=helgrind ./$(BUILD_DIR)/test_deadlock_dbg
	timeout 60s valgrind --tool=helgrind --error-exitcode=1 ./$(BUILD_DIR)/test_r6_dbg

smoke: $(BIN)
	@for cfg in D1 D2 D3 D4 D5; do \
		tmpcfg="/tmp/smoke_$$cfg.cfg"; \
		sed 's/^t:[0-9]\+/t:2/' "configs/$$cfg.cfg" > "$$tmpcfg"; \
		echo "=== SMOKE $$cfg (2s) ==="; \
		timeout 15s ./$(BIN) "$$tmpcfg" -s || exit 1; \
		rm -f "$$tmpcfg"; \
	done

clean:
	rm -rf $(BUILD_DIR) $(BIN) .test-build
