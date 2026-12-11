# ChaosBrake - cross-compilation for QNX 8.0 (x86_64)
# Run from a bash shell with the SDP environment loaded (see scripts/env.sh),
# or use ./scripts/build.sh, which loads it for you.

CC      := qcc -Vgcc_ntox86_64
CFLAGS  := -std=gnu11 -Wall -Wextra -O2 -Icommon/include -MMD -MP
LDFLAGS :=

# Extra libraries per process
LDLIBS_telemetry := -lsocket

BUILD := build

# Shared code, linked into every process
COMMON_SRC := $(wildcard common/src/*.c)
COMMON_OBJ := $(patsubst %.c,$(BUILD)/%.o,$(COMMON_SRC))

# Processes: each one is built only if <name>/main.c exists
APPS     := sim aeb guardian telemetry
APP_DIRS := $(foreach a,$(APPS),$(if $(wildcard $(a)/main.c),$(a)))
APP_BINS := $(addprefix $(BUILD)/bin/,$(APP_DIRS))

.PHONY: all clean
.SECONDARY:

all: $(COMMON_OBJ) $(APP_BINS)

$(BUILD)/%.o: %.c
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -c $< -o $@

# Each process: every .c file in its folder plus the shared code
define APP_RULE
$(BUILD)/bin/$(1): $(patsubst %.c,$(BUILD)/%.o,$(wildcard $(1)/*.c)) $$(COMMON_OBJ)
	@mkdir -p $$(dir $$@)
	$$(CC) $$(LDFLAGS) $$^ $$(LDLIBS_$(1)) -o $$@
endef
$(foreach a,$(APP_DIRS),$(eval $(call APP_RULE,$(a))))

clean:
	rm -rf $(BUILD)

-include $(COMMON_OBJ:.o=.d)
-include $(wildcard $(BUILD)/*/*.d)
