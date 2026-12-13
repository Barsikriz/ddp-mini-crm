CC ?= cc

CPPFLAGS += -Ibackend/include
CPPFLAGS += $(shell pkg-config --cflags libpq libcjson)

CFLAGS += -std=c17 -Wall -Wextra -Wpedantic -O2 -pthread

LDLIBS_DB := $(shell pkg-config --libs libpq)
LDLIBS_SERVER := $(LDLIBS_DB) $(shell pkg-config --libs libcjson) -lcivetweb -pthread

BUILD_DIR := build
SERVER := $(BUILD_DIR)/ddp-server
DB_TEST := $(BUILD_DIR)/db_test

COMMON_SRC := backend/src/db.c \
              backend/src/leads_repo.c

SERVER_SRC := backend/src/main.c \
              backend/src/router.c \
              backend/src/kanban_repo.c \
              backend/src/analytics_repo.c \
              backend/src/db.c
SERVER_SRC += backend/src/import_repo.c
DB_TEST_SRC := backend/src/db_test.c $(COMMON_SRC)

HEADERS := $(wildcard backend/include/*.h)

.PHONY: all clean server db_test

all: $(SERVER) $(DB_TEST)

server: $(SERVER)

db_test: $(DB_TEST)

$(BUILD_DIR):
	mkdir -p $(BUILD_DIR)

$(SERVER): $(SERVER_SRC) $(HEADERS) | $(BUILD_DIR)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(SERVER_SRC) -o $@ $(LDLIBS_SERVER)

$(DB_TEST): $(DB_TEST_SRC) $(HEADERS) | $(BUILD_DIR)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(DB_TEST_SRC) -o $@ $(LDLIBS_DB)

clean:
	rm -rf $(BUILD_DIR)
