CC ?= cc

CPPFLAGS += -Ibackend/include
CPPFLAGS += $(shell pkg-config --cflags libpq)

CFLAGS += -std=c17
CFLAGS += -Wall -Wextra -Wpedantic
CFLAGS += -O2

LDLIBS += $(shell pkg-config --libs libpq)

BUILD_DIR := build
DB_TEST := $(BUILD_DIR)/db_test

.PHONY: all clean

all: $(DB_TEST)

$(BUILD_DIR):
	mkdir -p $(BUILD_DIR)

$(DB_TEST): \
	backend/src/db_test.c \
	backend/src/db.c \
	backend/src/leads_repo.c \
	| $(BUILD_DIR)

	$(CC) $(CPPFLAGS) $(CFLAGS) $^ -o $@ $(LDLIBS)

clean:
	rm -rf $(BUILD_DIR)
compdb:
	rm -f compile_commands.json
	$(MAKE) clean
	bear -- $(MAKE)
