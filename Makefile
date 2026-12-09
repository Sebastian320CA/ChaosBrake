# ChaosBrake - compilacion cruzada para QNX 8.0 (x86_64)

CC      := qcc -Vgcc_ntox86_64
CFLAGS  := -std=gnu11 -Wall -Wextra -O2 -Icommon/include -MMD -MP
LDFLAGS :=
LDLIBS_telemetry := -lsocket


BUILD := build

COMMON_SRC := $(wildcard common/src/*.c)
COMMON_OBJ := $(patsubst %.c,$(BUILD)/%.o,$(COMMON_SRC))

# Procesos: se compilan solo si existe <nombre>/main.c
APPS     := sim aeb guardian telemetry chaos
APP_DIRS := $(foreach a,$(APPS),$(if $(wildcard $(a)/main.c),$(a)))
APP_BINS := $(addprefix $(BUILD)/bin/,$(APP_DIRS))

.PHONY: all clean
.SECONDARY:

all: $(COMMON_OBJ) $(APP_BINS)

$(BUILD)/%.o: %.c
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -c $< -o $@

LDLIBS_telemetry := -lsocket

# Cada proceso: todos los .c de su carpeta + el codigo comun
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
