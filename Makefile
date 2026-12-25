PYTHON ?= python3
OSCAR64 ?= oscar64
SPARKLE ?= sparkle
EXOMIZER ?= exomizer
C1541 ?= c1541
VICE ?= x64sc
MAME ?= mame
ARCADE_OUT ?= build/test-arcade
WALK_OUT ?= build/test-walkthrough
PAL_OUT ?= build/test-pal-$(MODE)
PAL_FLAGS ?=
SCORES_OUT ?= build/test-scores
MODE ?= release
LOADER ?= sparkle
SCENE ?= 0
OUT := build/$(MODE)$(if $(filter kernal,$(LOADER)),-kernal)
SOURCES := $(wildcard src/*.c src/*.h)
HOUSE_FILES := $(addprefix build/houses/,contacts.bin clouds.bin score.bin house1.bin house2.bin house3.bin poses.h)
HOUSE_STAMP := build/houses/.stamp
MODULES := $(addprefix $(OUT)/,title game)
GENERATED := $(foreach module,$(MODULES),$(module).prg $(addprefix $(module).raw.,prg asm dbj map int lbl))
FLAGS := -n -O2 -g -tf=prg -tm=c64

ifeq ($(LOADER),sparkle)
FLAGS += -dMB_SPARKLE
DISK_TOOL := tools/pack_sparkle.py --sparkle "$(SPARKLE)"
DISK_INPUTS := $(OUT)/title.raw.prg $(OUT)/game.raw.prg tools/pack_sparkle.py tools/monster-bash.sls
else ifeq ($(LOADER),kernal)
DISK_TOOL := tools/pack_disk.py --c1541 "$(C1541)"
DISK_INPUTS := $(OUT)/title.prg $(OUT)/game.prg tools/pack_disk.py
else
$(error LOADER must be sparkle or kernal)
endif

ifeq ($(MODE),invincible)
FLAGS += -dMB_INVINCIBLE
else ifneq ($(MODE),release)
$(error MODE must be release or invincible)
endif

.PHONY: all resources check test test-logic test-pal test-arcade test-walkthrough test-scores play clean
all: $(OUT)/monster-bash.d64

.PHONY: verify package play-release
verify package:
	$(PYTHON) tools/package.py $(if $(filter package,$@),--zip)

play-release:
	$(PYTHON) tools/package.py --play-copy
	$(PYTHON) tools/play.py --vice "$(VICE)" --disk build/play/monster-bash.d64

resources:
	$(PYTHON) tools/resources.py

# One generator for all seven files, including on GNU make 3.81.
ifneq ($(words $(wildcard $(HOUSE_FILES))),$(words $(HOUSE_FILES)))
.PHONY: $(HOUSE_STAMP)
endif
$(HOUSE_STAMP): tools/houses.py tools/cemetery.py resources.json | resources
	$(PYTHON) tools/houses.py build/houses
	@touch $@

$(HOUSE_FILES): | $(HOUSE_STAMP)
	@test -s $@

$(OUT)/game.raw.prg: $(SOURCES) $(HOUSE_FILES) $(HOUSE_STAMP) Makefile | resources
	@mkdir -p $(OUT)
	$(OSCAR64) $(FLAGS) -o=$@ src/main.c

$(OUT)/game.prg: $(OUT)/game.raw.prg
	$(EXOMIZER) sfx sys -t64 -n -Di_irq_exit=0 -o $@ $<

$(OUT)/title.raw.prg: $(SOURCES) resources.json Makefile | resources
	@mkdir -p $(OUT)
	$(OSCAR64) $(FLAGS) -o=$@ src/main_title.c

$(OUT)/title.prg: $(OUT)/title.raw.prg
	$(EXOMIZER) sfx sys -t64 -n -Di_irq_exit=0 -o $@ $<

$(OUT)/monster-bash.d64: $(DISK_INPUTS) $(HOUSE_FILES) $(HOUSE_STAMP) tools/payloads.py
	$(PYTHON) $(DISK_TOOL) --directory $(OUT)

check: all
	$(PYTHON) tools/resources.py
	$(PYTHON) $(DISK_TOOL) --directory $(OUT) --check

test-logic: $(HOUSE_FILES) $(HOUSE_STAMP)
	@mkdir -p $(OUT)/checks
	$(CC) -std=c99 -O2 -Wall -Wextra tests/model.c -o $(OUT)/checks/model
	$(OUT)/checks/model
	$(OSCAR64) -n -O2 -g -eai -o=$(OUT)/checks/mask.prg tests/mask_rows.c

test: all test-logic
	$(PYTHON) tests/smoke.py --vice "$(VICE)" --loader $(LOADER) --build $(OUT) --output build/test-$(MODE)-$(LOADER)

test-pal: all
	@test "$(LOADER)" = sparkle || { echo 'Use LOADER=sparkle for the PAL timing test.'; exit 1; }
	$(PYTHON) tests/timing.py --vice "$(VICE)" --build $(OUT) --output "$(PAL_OUT)" $(PAL_FLAGS)

test-arcade: all
	@test "$(MODE)" = release && test -n "$(ARCADE_ROMPATH)" || { echo 'Use MODE=release and set ARCADE_ROMPATH to the local MAME ROM directory.'; exit 1; }
	$(PYTHON) tests/arcade.py --mame "$(MAME)" --vice "$(VICE)" --loader $(LOADER) --rompath "$(ARCADE_ROMPATH)" --build $(OUT) --output "$(ARCADE_OUT)"

test-walkthrough: all
	@test "$(MODE)" = release && test "$(LOADER)" = sparkle || { echo 'Use MODE=release LOADER=sparkle for the walkthrough.'; exit 1; }
	$(PYTHON) tests/walkthrough.py --vice "$(VICE)" --build $(OUT) --output "$(WALK_OUT)"

test-scores: all
	@test "$(LOADER)" = sparkle || { echo 'Use LOADER=sparkle for high scores.'; exit 1; }
	$(PYTHON) tests/scores.py --vice "$(VICE)" --build $(OUT) --output "$(SCORES_OUT)"

play: all
	$(PYTHON) tools/play.py --vice "$(VICE)" --loader $(LOADER) --disk $(OUT)/monster-bash.d64 --scene $(SCENE)

clean:
	$(RM) $(GENERATED) $(OUT)/monster-bash.d64 $(HOUSE_FILES) $(HOUSE_STAMP)
	$(RM) $(OUT)/checks/model $(addprefix $(OUT)/checks/mask.,prg asm dbj int lbl map)
	$(RM) $(OUT)/start-house2.mon $(OUT)/start-house3.mon
