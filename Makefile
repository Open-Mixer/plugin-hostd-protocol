# SPDX-License-Identifier: GPL-3.0-or-later
# compiler
CC ?= gcc
PKG_CONFIG ?= pkg-config

# the one version of the library: VERSION holds it, and `make version-check` holds the spec's Version, the newest
# debian/changelog entry and package.json's (the npm package of the reply shapes) to it
VERSION := $(strip $(shell cat VERSION))

# the library: soname libplugin-hostd-protocol.so.<major>, the file <major>.<minor>.<patch>. While the version is 0.x
# the soname is bumped on any ABI change, a field appended to host_backend_t included.
NAME = plugin-hostd-protocol
MAJOR = 0
LIB_SO = lib$(NAME).so
LIB_SONAME = $(LIB_SO).$(MAJOR)
LIB_FILE = $(LIB_SO).$(VERSION)

# install paths
PREFIX = /usr/local
LIBDIR = $(PREFIX)/lib
INCLUDEDIR = $(PREFIX)/include
DATADIR = $(PREFIX)/share

# the flags mod-host builds this code with, so the library behaves as libmod-host-protocol does
# -g: the library carries debug info, which abidw reads the types of abi/*.abi from (abi-check compares them)
CFLAGS += -g
CFLAGS += -O3 -Wall -Wextra -std=gnu99 -fPIC -D_GNU_SOURCE -pthread
CFLAGS += -Wno-deprecated-declarations
CFLAGS += -Werror=implicit-function-declaration -Werror=return-type
ifeq ($(DEBUG), 1)
   CFLAGS += -O0 -g -DDEBUG
endif
# omx-dsp's curve function (omx_curve.h, header only), which the curve verbs draw with: the installed omx-dsp, the
# lower level this tree builds against (no version is typed, owner ruling 2026-11-24)
OMXDSP_CFLAGS := $(shell $(PKG_CONFIG) --cflags omx-dsp 2>/dev/null)
# the shapes' targets read JSON and a generator, and the documentation targets read the headers as text: no header
ifeq ($(filter clean version-check test-served-floor served-floor build-node install-node test-node-installed test-reply-shapes render-shapes check-shapes-render test-shapes-sabotage test-ts-package test-ts-client test-no-epoch test-packaging-modes test-no-backcompat test-no-fedora44 docs-site check-protocol-doc check-doc-gate contract-ratchet,$(MAKECMDGOALS)),)
ifeq ($(OMXDSP_CFLAGS),)
$(error no omx-dsp for pkg-config (omx-dsp-devel / libomx-dsp-dev): the curve verbs draw with its omx-dsp/curve.h)
endif
endif
INCS = -Iinclude $(OMXDSP_CFLAGS)
LDFLAGS += -Wl,--no-undefined

SRC = src/socket.c src/protocol.c src/utils.c src/host-dispatch.c src/host-curve.c src/host-scenario.c
OBJ = $(SRC:.c=.o)
# the public headers, installed under <includedir>/plugin-hostd-protocol (omx-contract docs/naming.md): mod-host's, which
# libmod-host-protocol installs under <includedir>/mod-host by their older names (protocol.h is commands.h here)
HEADERS = include/plugin-hostd-protocol/backend.h include/plugin-hostd-protocol/dispatch.h include/plugin-hostd-protocol/errors.h include/plugin-hostd-protocol/mod_host.h \
          include/plugin-hostd-protocol/scenario.h include/plugin-hostd-protocol/commands.h include/plugin-hostd-protocol/socket.h include/plugin-hostd-protocol/utils.h \
          include/plugin-hostd-protocol/numbers.h include/plugin-hostd-protocol/home.h

# the declared protocol (doc/protocol.md): plugin-hostd's protocol.h and the headers it includes, rendered by
# omx-contract from this tree's domains plugin-hostd-protocol, host and hosting-verb, nothing of plugin-db's package
# (#163: the pin words are this tree's domain pin); installed under
# <includedir>/plugin-hostd-protocol/, so a consumer includes <plugin-hostd-protocol/surface.h> with this package's
# Cflags. src/protocol.c reads the protocol version, hello's line and the extensions hello grants from them.
RENDERED = include/plugin-hostd-protocol/host_verbs.h include/plugin-hostd-protocol/vocabulary.h
# the probe domain's codes header (the render of the items of contract.d/probe marked x-c-codes), committed
PROBE_CODES = include/plugin-hostd-protocol/probe_codes.h
# the pin domain's codes header, the same way
PIN_CODES = include/plugin-hostd-protocol/pin_codes.h
# the estimate domain's codes header (the insert verdict's words), the same way
ESTIMATE_CODES = include/plugin-hostd-protocol/estimate_codes.h
# the resource hint carriers, rendered from the resource domain (contract.d/resource) by omx-contract's
# `render --package plugin-hostd-protocol` (W12 D2): the CLAP draft header, and the LV2 properties
# installed in this package's datadir; omx-contract carried both until the domain moved here
RESOURCE_HINTS = include/plugin-hostd-protocol/resource_hints.h
HINTS_TTL = lv2/omx-resource-hints.ttl
PROTOCOL_HEADERS = include/plugin-hostd-protocol/surface.h include/plugin-hostd-protocol/search_paths.h $(PROBE_CODES) $(PIN_CODES) $(ESTIMATE_CODES) $(RESOURCE_HINTS) $(RENDERED)

PC_LIBDIR = $(patsubst $(PREFIX)/%,$${prefix}/%,$(LIBDIR))
PC_INCLUDEDIR = $(patsubst $(PREFIX)/%,$${prefix}/%,$(INCLUDEDIR))
PC_DATADIR = $(patsubst $(PREFIX)/%,$${prefix}/%,$(DATADIR))

all: $(LIB_SO)

$(OBJ): $(HEADERS) $(PROTOCOL_HEADERS) src/session.h src/reply-words.h src/host-curve.h

src/%.o: src/%.c
	$(CC) $(INCS) $(CFLAGS) -c -o $@ $<

$(LIB_FILE): $(OBJ)
	$(CC) $(OBJ) $(LDFLAGS) -shared -Wl,-soname,$(LIB_SONAME) -lpthread -lm -o $@

$(LIB_SONAME): $(LIB_FILE)
	ln -sf $(LIB_FILE) $@

$(LIB_SO): $(LIB_SONAME)
	ln -sf $(LIB_SONAME) $@

# the protocol's Python packages into PYTHON3_SITELIB, both noarch: python3-plugin-hostd-client (plugin_hostd_client, the
# transport; issue 45) and python3-plugin-hostd-protocol (plugin_hostd_protocol, the codec of the declared commands and
# replies; issue 46). The codec's _installed.py is written here with where this package puts the files it reads, so the
# installed codec needs no -devel package to find them.
PYTHON3_SITELIB ?= $(shell python3 -c 'import sysconfig; print(sysconfig.get_path("purelib"))')
.PHONY: install-python install-python-client install-python-codec
install-python: install-python-client install-python-codec

install-python-client:
	install -d $(DESTDIR)$(PYTHON3_SITELIB)/plugin_hostd_client
	install -m 0644 clients/python/plugin_hostd_client/__init__.py $(DESTDIR)$(PYTHON3_SITELIB)/plugin_hostd_client/

install-python-codec:
	install -d $(DESTDIR)$(PYTHON3_SITELIB)/plugin_hostd_protocol
	install -m 0644 clients/python/plugin_hostd_protocol/__init__.py clients/python/plugin_hostd_protocol/__main__.py $(DESTDIR)$(PYTHON3_SITELIB)/plugin_hostd_protocol/
	printf '# GENERATED by make install-python: where this package put the files the codec reads\nTABLE = "%s"\nCONTRACT_DIRS = ("%s",)\nDATADIR = "%s"\nOMX_CONTRACT_DATADIR = "%s"\n' \
	    '$(DATADIR)/$(NAME)/plugin-hostd-protocol.json' '$(CONTRACTDIR)' '$(DATADIR)' '$(or $(shell $(PKG_CONFIG) --variable=datadir omx-contract 2>/dev/null),/usr/share/omx-contract)' \
	    > $(DESTDIR)$(PYTHON3_SITELIB)/plugin_hostd_protocol/_installed.py

install: $(LIB_FILE)
	install -d $(DESTDIR)$(LIBDIR)/pkgconfig $(DESTDIR)$(INCLUDEDIR)/$(NAME) $(DESTDIR)$(DATADIR)/$(NAME)
	install -m 755 $(LIB_FILE) $(DESTDIR)$(LIBDIR)/
	ln -sf $(LIB_FILE) $(DESTDIR)$(LIBDIR)/$(LIB_SONAME)
	ln -sf $(LIB_SONAME) $(DESTDIR)$(LIBDIR)/$(LIB_SO)
	install -m 644 $(HEADERS) $(DESTDIR)$(INCLUDEDIR)/$(NAME)/
	install -m 644 tests/host-scenarios.txt tests/host_scenarios.c tests/socket_conformance.py doc/protocol.md $(DESTDIR)$(DATADIR)/$(NAME)/
	install -m 644 $(PROTOCOL_HEADERS) $(DESTDIR)$(INCLUDEDIR)/$(NAME)/
	install -m 644 protocol/plugin-hostd-protocol.json $(DESTDIR)$(DATADIR)/$(NAME)/plugin-hostd-protocol.json
	install -m 644 grammar/plugin-hostd-protocol.abnf $(DESTDIR)$(DATADIR)/$(NAME)/plugin-hostd-protocol.abnf
	install -m 644 $(HINTS_TTL) $(DESTDIR)$(DATADIR)/$(NAME)/omx-resource-hints.ttl
	install -m 644 protocol/plugin-hostd.json $(DESTDIR)$(DATADIR)/$(NAME)/plugin-hostd.json
	install -m 644 protocol/plugin-hostd.schema.json $(DESTDIR)$(DATADIR)/$(NAME)/plugin-hostd.schema.json
	install -d $(DESTDIR)$(DATADIR)/$(NAME)/shapes
	install -m 644 shapes/*.schema.json $(DESTDIR)$(DATADIR)/$(NAME)/shapes/
	install -m 644 protocol/mod-host.json $(DESTDIR)$(DATADIR)/$(NAME)/mod-host.json
	install -m 644 tools/protocol-gen.c $(DESTDIR)$(DATADIR)/$(NAME)/protocol-gen.c
	install -m 644 tools/surface_names.h $(DESTDIR)$(DATADIR)/$(NAME)/surface_names.h
	install -m 644 clients/fixtures/codec.json $(DESTDIR)$(DATADIR)/$(NAME)/codec-fixtures.json
	install -m 755 tools/identity-ratchet.py $(DESTDIR)$(DATADIR)/$(NAME)/identity-ratchet.py
	install -m 755 tools/search-paths-ratchet.py $(DESTDIR)$(DATADIR)/$(NAME)/search-paths-ratchet.py
	install -m 755 tools/numbers-ratchet.py tools/comma-language.sh tools/home-ratchet.py $(DESTDIR)$(DATADIR)/$(NAME)/
	sed -e 's,@PREFIX@,$(PREFIX),' -e 's,@LIBDIR@,$(PC_LIBDIR),' -e 's,@INCLUDEDIR@,$(PC_INCLUDEDIR),' \
	    -e 's,@DATADIR@,$(PC_DATADIR),' -e 's,@VERSION@,$(VERSION),' $(NAME).pc.in > $(DESTDIR)$(LIBDIR)/pkgconfig/$(NAME).pc
	chmod 644 $(DESTDIR)$(LIBDIR)/pkgconfig/$(NAME).pc

# ---------------------------------------------------------------------------------------------------------------------
# tests: none needs JACK, a plugin or a network beyond 127.0.0.1

TEST_CFLAGS = $(filter-out -O3,$(CFLAGS)) -O1 -g -Werror
# the sources are compiled into the sanitized tests as they are; a distribution's _FORTIFY_SOURCE flags their unchecked
# write() calls, which mod-host leaves unchecked too
SAN = -fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer -Wno-error=unused-result
TEST_PROGS = tests/socket-server tests/feedback_lines tests/bounds_test tests/number_test tests/protocol_test tests/protocol_commands_test tests/host_scenarios tests/golden-run tests/fixes_test tests/forms_test \
             tests/hello_test tests/curve_test tests/monitor_test tests/runner_test tests/decimal_point_test tests/home_test \
             tests/socket-test tests/bind-test tests/adopt-test tests/users-test tests/utils-test

# the documentation gate (doxygen over the headers against tools/doxygen.baseline, ruff on the Python clients, both only
# shrinking against the base) is Open-Mixer/.github's doc-gate, one script for every repository, run by CI as the job
# doc-gates of public-sources.yml. Locally: DOC_GATE=<a .github checkout>/.github/actions/doc-gate/doc-gate.sh and
# DOC_GATE_BASE=origin/devel (empty is refused, never a skipped compare). Needs doxygen 1.9.8 (tools/doxygen.version) and ruff.
DOC_GATE ?=
DOC_GATE_BASE ?= origin/devel
.PHONY: check-doc-gate
check-doc-gate:
	@test -x "$(DOC_GATE)" || { echo "check-doc-gate: FAIL - DOC_GATE '$(DOC_GATE)' is not the doc-gate.sh of a Open-Mixer/.github checkout" >&2; exit 1; }
	$(DOC_GATE) --doxyfile tools/Doxyfile --baseline tools/doxygen.baseline --pin tools/doxygen.version \
	  --py clients/python --ruff-config ruff.toml --ruff-version 0.17.5 --base "$(DOC_GATE_BASE)"

test: test-protocol test-protocol-commands test-utils test-socket test-socket-conformance test-socket-conformance-sabotage test-bind test-adopt test-users test-users-sabotage test-golden test-golden-modhost test-decimal-point test-home \
      test-fixes test-fixes-sabotage test-forms test-node-group test-forms-sabotage test-hello test-curve test-monitor test-runner test-runner-quiet test-hello-sabotage test-bind-sabotage test-install test-abi version-check \
      check-generated test-probe-words test-pin-words test-identity test-param-scales test-grouping-reasons test-placement-words test-estimate-words test-protocol-domain test-domain-renders check-protocol-doc test-feedback-args test-transient-codes test-search-paths test-surface test-property-rows test-reply-args test-verb-table test-mod-host-json test-generated-sabotage test-default-lv2-worker test-ask-unknown test-code-text test-client test-codec test-nul test-no-floors test-requires-list test-probe-format test-no-clap-core-read test-no-plugin-db-read test-bounds test-number test-no-epoch test-no-backcompat test-no-fedora44 test-same-pass \
      test-fuzz-record-lines test-fuzz-seeds \
      test-client-installed \
      test-curve-words \
      test-rpm-name-on-debian

# no workflow names Fedora 44 (the owner's ruling, 2026-11-19): tests/no_fedora44_test.py
test-no-fedora44:
	python3 tests/no_fedora44_test.py .

# a release is never below the highest version the channel ever served any of its packages at (#180): the tool over a
# channel made in the test, and each part of the tool broken in turn; served-floor reads the real channel (network).
# Both need git, which the package builds do not have: ci.yml runs them, not make test
test-served-floor:
	python3 tests/served_floor_test.py .
	sh tests/served-floor-sabotage.sh

served-floor:
	python3 tools/served-floor.py

# the main RPM's name is a Debian package or a versioned Provides, so plugin-hostd-full installs from either channel (#180)
test-rpm-name-on-debian:
	python3 tests/rpm_name_on_debian_test.py .

# no package of this source carries an epoch (the owner's ruling, 2026-11-18): tests/epoch_test.py
test-no-epoch:
	python3 tests/epoch_test.py .

# install-node sets the #! files' mode and the packaging restates it: the spec's %install and debian/rules (tests/packaging-modes.sh)
test-packaging-modes:
	sh tests/packaging-modes.sh .

# no backward-compatibility path is left in the tree (#109): tests/no-backcompat.sh
test-no-backcompat:
	sh tests/no-backcompat.sh .

# the release workflow reads the same-pass list as plugin-hostd does (.github/release-same-pass at the built commit)
test-same-pass:
	python3 tests/same_pass_test.py .

# no hand-kept version: no requirement of the spec, debian/control or package.json types a version, the relations
# between this tree's own packages are generated (= version), and there is no packaging/deps.txt (owner ruling 2026-11-24)
test-no-floors:
	python3 tests/no_floors.py .

# info.x-requires is a sorted list of names or absent: the one reader refuses the old map of floors, [] and an unsorted
# list by name (tests/requires_list_test.py)
.PHONY: test-requires-list
test-requires-list:
	python3 tests/requires_list_test.py

# the probe output is format 2.0, the one its readers read (#172): protocol.h's major and minor are pinned
.PHONY: test-probe-format
test-probe-format:
	python3 tests/probe_format_test.py .

# this tree's build reads nothing of omx-clap-core: the release chain publishes this protocol first (#67)
.PHONY: test-no-clap-core-read
test-no-clap-core-read:
	python3 tests/no_clap_core_read.py .

# this tree's build reads nothing of plugin-db: plugin-db builds on this protocol (#163, plugin-db#34)
.PHONY: test-no-plugin-db-read
test-no-plugin-db-read:
	python3 tests/no_plugin_db_read.py .

# the protocol, the dispatcher and the scenario corpus over a fake backend, as mod-host's test-protocol runs them
test-protocol: tests/protocol_test
	./tests/protocol_test

test-protocol-commands: tests/protocol_commands_test
	./tests/protocol_commands_test

tests/protocol_test tests/protocol_commands_test tests/host_scenarios: tests/%: tests/%.c tests/limit.h $(OBJ)
	$(CC) $(INCS) $(TEST_CFLAGS) -o $@ $< $(OBJ) -lpthread -lm

# the input splitter, the NUL framing of the socket and the default bind address, with AddressSanitizer
test-utils: tests/utils-test
	./tests/utils-test
test-socket: tests/socket-test
	./tests/socket-test

# the framing of the library over a real socket, by tests/socket_conformance.py against tests/socket-server; the script's
# own self-test beside it. tests/socket-conformance-sabotage.sh holds the first to failing when the framing is broken
test-socket-conformance: tests/socket-server
	python3 -I tests/socket_conformance_test.py
	./tests/socket_conformance.sh --fuzz 20000
test-socket-conformance-sabotage:
	sh tests/socket-conformance-sabotage.sh "$(CC)" "$(INCS) $(TEST_CFLAGS) $(SAN)"
test-bind: tests/bind-test
	./tests/bind-test
# one daemon on a port: tests/bind-sabotage.sh holds test-bind to failing when the rule is broken
test-bind-sabotage:
	sh tests/bind-sabotage.sh "$(CC)" "$(INCS) $(TEST_CFLAGS) $(SAN)"

# socket_adopt: the caller's bound socket served, a second bind on its port refused
test-adopt: tests/adopt-test
	./tests/adopt-test
# whom the ports serve: the arms with a second user run as root
test-users: tests/users-test
	./tests/users-test
test-users-sabotage:
	sh tests/users-sabotage.sh "$(CC)" "$(INCS) $(TEST_CFLAGS) $(SAN)"

tests/socket-test tests/socket-server tests/bind-test tests/adopt-test tests/users-test: tests/%: tests/%.c tests/limit.h src/socket.c include/plugin-hostd-protocol/socket.h
	$(CC) $< -std=gnu99 -D_GNU_SOURCE -O1 -g -Wall -Wextra -fsanitize=address -fno-omit-frame-pointer -Iinclude -lpthread -o $@
tests/utils-test: tests/utils-test.c src/utils.c include/plugin-hostd-protocol/utils.h
	$(CC) $< -std=gnu99 -D_GNU_SOURCE -O1 -g -Wall -Wextra -fsanitize=address -fno-omit-frame-pointer -Iinclude -lm -o $@

# The golden transcript (tests/golden.c): the scenario corpus and both fuzz seed corpora over a real socket, each
# command answered nine ways. test-golden holds the library to tests/golden/plugin-hostd-protocol.txt byte for byte;
# test-golden-modhost holds that file to tests/golden/mod-host-protocol.txt, what libmod-host-protocol 0.10.6-11.3
# answered: every exchange the same, except the ones tests/golden/deviations.txt names, which must differ.
GOLDEN_INPUTS = tests/host-scenarios.txt $(sort $(wildcard fuzz/corpus/protocol/*)) \
                $(addprefix dispatch:,$(sort $(wildcard fuzz/corpus/dispatch/*)))
GOLDEN_PORT ?= 15570

tests/golden-run: tests/golden.c tests/limit.h $(LIB_SO)
	$(CC) $(INCS) $(TEST_CFLAGS) -o $@ $< -L. -l$(NAME) -Wl,-rpath,$(CURDIR) -lpthread -lm

test-golden: tests/golden-run
	@set -e; tmp=$$(mktemp); trap 'rm -f $$tmp' EXIT; \
	LC_ALL=C GOLDEN_PORT=$(GOLDEN_PORT) ./tests/golden-run $(GOLDEN_INPUTS) > $$tmp; \
	cmp $$tmp tests/golden/plugin-hostd-protocol.txt || { diff -u tests/golden/plugin-hostd-protocol.txt $$tmp | head -40; exit 1; }; \
	echo "golden: $$(grep -c '^#' $$tmp) exchanges, byte-identical to tests/golden/plugin-hostd-protocol.txt"

test-golden-modhost:
	python3 tests/golden-compare.py tests/golden/mod-host-protocol.txt tests/golden/plugin-hostd-protocol.txt \
	    tests/golden/deviations.txt

# a number keeps its point in a process whose language writes a comma (numbers.h): the golden exchanges, the feedback lines
# and what the header promises beside them (tests/decimal-point.sh); a header that works in the language it finds turns them
# red; and no number of the library goes past the header (tools/numbers-ratchet.py, installed for the hosts)
test-decimal-point: tests/golden-run tests/protocol_test tests/decimal_point_test
	sh tests/decimal-point.sh tests $(GOLDEN_INPUTS)
	sh tests/decimal-point-sabotage.sh "$(GOLDEN_INPUTS)" $(CC) $(INCS) $(TEST_CFLAGS) -Wno-error=unused-result
	python3 tools/numbers-ratchet.py --self-test
	python3 tools/numbers-ratchet.py $(SRC) $(wildcard src/*.h) $(HEADERS) $(PROTOCOL_HEADERS)

tests/decimal_point_test: tests/decimal_point_test.c include/plugin-hostd-protocol/numbers.h
	$(CC) $(INCS) $(TEST_CFLAGS) -o $@ $<

# the user's home and state directory (home.h), and the ratchet that keeps every host on it (tools/home-ratchet.py)
test-home: tests/home_test
	./tests/home_test
	python3 tools/home-ratchet.py --self-test
	python3 tools/home-ratchet.py $(SRC) $(wildcard src/*.h) $(HEADERS)

tests/home_test: tests/home_test.c include/plugin-hostd-protocol/home.h $(PROTOCOL_HEADERS)
	$(CC) $(INCS) $(TEST_CFLAGS) $(SAN) -o $@ $<

# rewrite our transcript after a deliberate change (and name each changed exchange in deviations.txt)
golden-update: tests/golden-run
	LC_ALL=C GOLDEN_PORT=$(GOLDEN_PORT) ./tests/golden-run $(GOLDEN_INPUTS) > tests/golden/plugin-hostd-protocol.txt

# mod-host's transcript, from the libmod-host-protocol that pkg-config finds (MODHOST_PREFIX=<its install prefix>),
# over the inputs MODHOST_INPUTS names (default: this tree's)
MODHOST_PREFIX ?=
MODHOST_INPUTS ?= $(GOLDEN_INPUTS)
golden-modhost:
	@set -e; tmp=$$(mktemp -d); trap 'rm -rf $$tmp' EXIT; \
	export PKG_CONFIG_PATH=$(if $(MODHOST_PREFIX),$(MODHOST_PREFIX)/lib/pkgconfig:)$$PKG_CONFIG_PATH; \
	$(CC) $$($(PKG_CONFIG) --cflags mod-host-protocol) $(TEST_CFLAGS) -o $$tmp/golden tests/golden.c \
	    $$($(PKG_CONFIG) --libs mod-host-protocol) $(if $(MODHOST_PREFIX),-Wl$(comma)-rpath$(comma)$(MODHOST_PREFIX)/lib) -lpthread -lm; \
	ldd $$tmp/golden | grep 'libmod-host-protocol'; \
	LC_ALL=C GOLDEN_PORT=$(GOLDEN_PORT) $$tmp/golden $(MODHOST_INPUTS) > tests/golden/mod-host-protocol.txt
comma := ,

# the fixes of plugin-hostd#371 and #372, and of #11 and #12 (tests/fixes_test.c), against the sources with
# AddressSanitizer and UndefinedBehaviorSanitizer
test-fixes: tests/fixes_test
	./tests/fixes_test

tests/fixes_test: tests/fixes_test.c $(SRC) $(HEADERS)
	$(CC) $(INCS) $(TEST_CFLAGS) $(SAN) -o $@ $< $(SRC) -lpthread -lm

# a verb of more than one form (the verb table's preset_show) runs the form its arguments fit (tests/forms_test.c), with
# AddressSanitizer and UndefinedBehaviorSanitizer; and the first-form behaviour put back must make it fail
test-forms: tests/forms_test
	./tests/forms_test

tests/forms_test: tests/forms_test.c $(SRC) $(HEADERS)
	$(CC) $(INCS) $(TEST_CFLAGS) $(SAN) -o $@ $< $(SRC) -lpthread -lm

# the word of controller_set node_group= (tests/node_group_test.c: the validator, at 63 and 64 bytes, a bad character,
# the word none; tests/node_group_pattern_test.py: the declared type takes the same)
test-node-group: tests/node_group_test
	./tests/node_group_test
	python3 tests/node_group_pattern_test.py

tests/node_group_test: tests/node_group_test.c include/plugin-hostd-protocol/surface.h
	$(CC) $(INCS) $(TEST_CFLAGS) $(SAN) -o $@ $<

test-forms-sabotage:
	sh tests/forms-sabotage.sh "$(CC)" "$(INCS) $(TEST_CFLAGS) $(SAN)"

# hello and request tags (tests/hello_test.c), over the library's own server and its feedback port, with
# AddressSanitizer and UndefinedBehaviorSanitizer: a client that never sends hello is answered as before
HELLO_PORT ?= 15590
test-hello: tests/hello_test
	HELLO_PORT=$(HELLO_PORT) ./tests/hello_test

# the scenario runner reads "not found" by the host's levels (tests/runner_test.c): a verb not required of the host is
# one it does not serve, a required one fails; test-hello-sabotage breaks this too
test-runner: tests/runner_test
	./tests/runner_test

# the demonstration asserts its refusal (an ok line naming it, no FAIL line), and an unexpected refusal still fails
# (tests/runner-quiet.sh, with its sabotage)
test-runner-quiet: tests/runner_test
	bash tests/runner-quiet.sh ./tests/runner_test

# the test takes the memory away from the loader, one allocation at a time
RUNNER_WRAP = -Wl,--wrap=malloc,--wrap=realloc,--wrap=strdup
tests/runner_test: tests/runner_test.c $(SRC) $(HEADERS) $(PROTOCOL_HEADERS) src/session.h
	$(CC) $(INCS) $(TEST_CFLAGS) $(SAN) -o $@ $< $(SRC) $(RUNNER_WRAP) -lpthread -lm

# a port of its own: under make -j it runs beside test-hello, and a port one daemon holds is refused to another
HELLO_SABOTAGE_PORT ?= 15594
test-hello-sabotage:
	HELLO_PORT=$(HELLO_SABOTAGE_PORT) RUNNER_WRAP="$(RUNNER_WRAP)" sh tests/hello-sabotage.sh "$(CC)" "$(INCS) $(TEST_CFLAGS) $(SAN)"

tests/hello_test: tests/hello_test.c tests/test-client.h tests/limit.h $(SRC) $(HEADERS) $(PROTOCOL_HEADERS) src/session.h
	$(CC) $(INCS) $(TEST_CFLAGS) $(SAN) -o $@ $< $(SRC) -lpthread -lm

# the curve verbs (tests/curve_test.c): curve_points is omx_curve_points over the values the instance holds, a binding
# kept, replaced, started again and dropped with its instance, each refusal by its code
CURVE_PORT ?= 15596
# the grammar's curve-origin and curve-leg alternatives are omx-dsp's words, read from its installed curve_words.h, and the
# sabotage that drops and adds one of each
.PHONY: test-curve-words
test-curve-words:
	python3 tests/curve_words_test.py $(OMXDSP_CFLAGS)
	sh tests/curve-words-sabotage.sh $(OMXDSP_CFLAGS)

test-curve: tests/curve_test
	CURVE_PORT=$(CURVE_PORT) ./tests/curve_test

tests/curve_test: tests/curve_test.c tests/test-client.h tests/limit.h $(SRC) $(HEADERS) $(PROTOCOL_HEADERS) src/host-curve.h
	$(CC) $(INCS) $(TEST_CFLAGS) $(SAN) -o $@ $< $(SRC) -lpthread -lm

# monitor_output_off (tests/monitor_test.c): a monitor ended once, one the connection did not set refused (-543), every
# monitor ended with the connection that set it, and an instance's gone with its remove
MONITOR_PORT ?= 15598
test-monitor: tests/monitor_test
	MONITOR_PORT=$(MONITOR_PORT) ./tests/monitor_test

tests/monitor_test: tests/monitor_test.c tests/test-client.h tests/limit.h $(SRC) $(HEADERS) $(PROTOCOL_HEADERS) src/session.h
	$(CC) $(INCS) $(TEST_CFLAGS) $(SAN) -o $@ $< $(SRC) -lpthread -lm

# each fix taken out again in a scratch copy of the sources: fixes_test must fail on each
test-fixes-sabotage:
	sh tests/fixes-sabotage.sh "$(CC)" "$(INCS) $(TEST_CFLAGS) $(SAN)"

# install as a consumer meets it: links, soname, headers standing alone, the corpus, the .pc file, a consumer built
# from pkg-config alone, and mod-host's framing, command-table and bind checks against the installed library
test-install: $(LIB_FILE)
	sh tests/install-check.sh

# the exported symbols: the ones libmod-host-protocol.so.0 exports, no more and no fewer (abi/$(LIB_SONAME).symbols);
# with abidw and abidiff installed, abi-check compares the types as well against abi/$(LIB_SONAME).abi
ABI_SYMBOLS = abi/$(LIB_SONAME).symbols
ABI_BASELINE = abi/$(LIB_SONAME).abi
test-abi: $(LIB_FILE)
	@set -e; tmp=$$(mktemp); trap 'rm -f $$tmp' EXIT; \
	nm -D --defined-only $(LIB_FILE) | awk '$$2 ~ /^[TDBRVW]$$/ { print $$3 }' | LC_ALL=C sort > $$tmp; \
	diff -u $(ABI_SYMBOLS) $$tmp; echo "abi: $$(wc -l < $$tmp) exported symbols as $(ABI_SYMBOLS) lists"

abi-symbols: $(LIB_FILE)
	nm -D --defined-only $(LIB_FILE) | awk '$$2 ~ /^[TDBRVW]$$/ { print $$3 }' | LC_ALL=C sort > $(ABI_SYMBOLS)

abi-stage: $(LIB_FILE)
	rm -rf build/abi
	$(MAKE) install DESTDIR=$(CURDIR)/build/abi PREFIX=/usr LIBDIR=/usr/lib

abi-baseline: abi-stage
	abidw --headers-dir build/abi/usr/include/$(NAME) --out-file $(ABI_BASELINE) build/abi/usr/lib/$(LIB_FILE)

abi-check: abi-stage
	abidiff --headers-dir2 build/abi/usr/include/$(NAME) $(ABI_BASELINE) build/abi/usr/lib/$(LIB_FILE)

# ---------------------------------------------------------------------------------------------------------------------
# the declared protocol: the verb table, the JSON of protocol.h, mod-host's commands, the grammar and the protocol page,
# each written from the declarations by a tool of tools/, never by hand. `make gen` writes them, `make check-generated`
# and `make check-protocol-doc` fail on any drift.
#
#   tools/surface_names.h                 tools/surface-names.py, the names of surface.h's defines and tables and of the
#                                         two rendered headers' words, read from their #define lines
#   protocol/plugin-hostd.json            tools/protocol-gen json, compiled against include/plugin-hostd-protocol/surface.h;
#                                         its surface section is every listed name as the compiler expands it (CSD-08)
#   protocol/mod-host.json                tools/mod-host-json.py, from include/plugin-hostd-protocol/mod_host.h, commands.h, errors.h
#   protocol/plugin-hostd-protocol.json   tools/protocol-table.py, the one table merged from the three above and
#                                         contract.d/plugin-hostd-protocol/plugin-hostd-protocol.json; it refuses a word of ours that changes a mod-host word
#   grammar/plugin-hostd-protocol.abnf    tools/abnf-gen.py, grammar/core.abnf and a rule per word of the table
#   fuzz/corpus-abnf/                     tools/abnf-corpus.py, seeds from the grammar (check-generated reads the
#                                         SHA-256 of the grammar they were written from)
#   src/reply-words.h                     tools/reply-words.py, the error word of each refusal number of the table
#   doc/overview.md                       the region host-verbs, tools/protocol-gen splice
#   doc/protocol.md                       tools/protocol-doc.py, from all of the above
#
# the parameter scales of protocol.h (PHD_PARAM_SCALES) are written by tools/param-scales-gen.py from omx-contract's domain
# param, read from the contract directory (OMX_CONTRACT_PATH, then the installed one): protocol-gen needs no omx-contract header.
GEN = build/protocol-gen

$(GEN): tools/protocol-gen.c tools/surface_names.h $(PROTOCOL_HEADERS)
	@mkdir -p $(dir $@)
	$(CC) -Wall -Wextra -Werror -std=gnu99 -Iinclude -o $@ tools/protocol-gen.c

gen:
	python3 tools/surface-names.py
	$(MAKE) --no-print-directory $(GEN)
	$(GEN) json > protocol/plugin-hostd.json.new && mv protocol/plugin-hostd.json.new protocol/plugin-hostd.json
	python3 tools/mod-host-json.py include/plugin-hostd-protocol > protocol/mod-host.json.new && mv protocol/mod-host.json.new protocol/mod-host.json
	python3 tools/protocol-table.py > protocol/plugin-hostd-protocol.json.new && \
	    mv protocol/plugin-hostd-protocol.json.new protocol/plugin-hostd-protocol.json
	python3 tools/abnf-gen.py > grammar/plugin-hostd-protocol.abnf.new && \
	    mv grammar/plugin-hostd-protocol.abnf.new grammar/plugin-hostd-protocol.abnf
	python3 tools/reply-words.py > src/reply-words.h.new && mv src/reply-words.h.new src/reply-words.h
	python3 tools/probe-words-gen.py
	python3 tools/pin-words-gen.py
	python3 tools/identity-gen.py
	python3 tools/search-paths.py
	python3 tools/param-scales-gen.py
	python3 tools/estimate-words-gen.py
	python3 tools/placement-words.py
	$(MAKE) --no-print-directory render-domains
	$(GEN) splice doc/overview.md > doc/overview.md.new && mv doc/overview.md.new doc/overview.md
	$(MAKE) --no-print-directory protocol-doc

check-generated: $(GEN)
	@set -e; tmp=$$(mktemp -d); trap 'rm -rf $$tmp' EXIT; \
	python3 tools/surface-names.py --check; \
	$(GEN) json > $$tmp/json; cmp $$tmp/json protocol/plugin-hostd.json; \
	python3 tools/mod-host-json.py include/plugin-hostd-protocol > $$tmp/mod-host.json; cmp $$tmp/mod-host.json protocol/mod-host.json; \
	python3 tools/protocol-table.py --check; \
	python3 tools/abnf-gen.py --check; \
	python3 tools/reply-words.py --check; \
	python3 tools/probe-words-gen.py --check; \
	python3 tools/param-scales-gen.py --check; \
	python3 tools/pin-words-gen.py --check; \
	python3 tools/identity-gen.py --check; \
	python3 tools/search-paths.py --check; \
	python3 tools/estimate-words-gen.py --check; \
	python3 tools/placement-words.py --check; \
	$(MAKE) --no-print-directory check-domain-renders; \
	$(GEN) splice doc/overview.md > $$tmp/readme; cmp $$tmp/readme doc/overview.md; \
	sha256sum -c --quiet $(ABNF_CORPUS)/GRAMMAR.sha256 || { echo "$(ABNF_CORPUS) is not written from this grammar: run make fuzz-abnf-corpus"; exit 1; }; \
	$(GEN) regions > $$tmp/regions; test -s $$tmp/regions; \
	while read r; do grep -q "BEGIN GENERATED protocol:$$r\( .*\)\?$$" doc/overview.md || { echo "region $$r is in no file"; exit 1; }; done < $$tmp/regions; \
	echo "generated files are current"

protocol-doc:
	python3 tools/protocol-doc.py > doc/protocol.md.tmp && mv doc/protocol.md.tmp doc/protocol.md

check-protocol-doc:
	python3 tools/protocol-doc.py --check

# The published reference: Open-Mixer/.github's docs-publish.yml runs this with DOCS_OUT, an empty absolute directory,
# then renders the Markdown and, at a release tag, publishes the tree under
# https://www.openmixer.org/reference/plugin-hostd-protocol/<version>/. The two base-free doc checks run first: the
# verb reference doc/protocol.md is what tools/protocol-doc.py renders from protocol/ (check-protocol-doc), and every
# public C symbol is documented or in the shrink-only baseline (the doc-gates job, not this target). Then only what the tree generates or
# keeps: the C API reference doxygen renders from the headers (api/), doc/ and docs/.
.PHONY: docs-site
docs-site: check-protocol-doc
	@case "$(DOCS_OUT)" in /*) ;; *) echo "docs-site: FAIL - DOCS_OUT '$(DOCS_OUT)' is not an absolute directory: name the directory the reference is written to" >&2; exit 1;; esac
	rm -rf build/doxygen && mkdir -p build/doxygen
	DOXYGEN_LOG=build/doxygen/warnings.log DOXYGEN_OUT=build/doxygen doxygen tools/Doxyfile >/dev/null
	@test -f build/doxygen/html/index.html || { echo "docs-site: FAIL - doxygen wrote no build/doxygen/html/index.html" >&2; exit 1; }
	mkdir -p $(DOCS_OUT)/api $(DOCS_OUT)/doc $(DOCS_OUT)/docs
	cp -a build/doxygen/html/. $(DOCS_OUT)/api/
	cp README.md COPYING $(DOCS_OUT)/
	cp doc/*.md $(DOCS_OUT)/doc/
	cp docs/*.md $(DOCS_OUT)/docs/

# the host verb table of protocol.h has a row for every verb a controller sends, no more and no fewer; and each of its
# rules broken in a scratch copy of the header turns it red; the scenario list exercises every verb a console's host
# backend declares (tests/scenario_verbs.py)
# every feedback line of plugin-hostd's own declares its arguments by name and type in the table, and one line of each
# shape, printed through the daemon's own formats, decodes against them (plugin-hostd-protocol#17)
tests/feedback_lines: tests/feedback_lines.c $(PROTOCOL_HEADERS)
	$(CC) -Wall -Wextra -Werror -std=gnu99 -Iinclude -o $@ tests/feedback_lines.c

test-feedback-args: tests/feedback_lines
	./tests/feedback_lines > tests/feedback_lines.out
	python3 tests/feedback_args.py protocol/plugin-hostd-protocol.json tests/feedback_lines.out

# protocol.h's inline functions read no word past their count and write no byte past their size (tests/bounds_test.c),
# under AddressSanitizer: an array of exactly count words, a buffer of size 0 before a guard byte (#71, #72)
tests/bounds_test: tests/bounds_test.c $(PROTOCOL_HEADERS)
	$(CC) -Wall -Wextra -Werror -std=gnu99 -O1 -g $(SAN) -Iinclude -o $@ tests/bounds_test.c

test-bounds: tests/bounds_test
	./tests/bounds_test

# phd_number_in's grammar, one named arm a spelling: one spelling a value, the caller's range and no other, a word past
# the type refused (tests/number_test.c, #73); under the sanitizers, so an overflow in the reading is seen
tests/number_test: tests/number_test.c $(PROTOCOL_HEADERS)
	$(CC) -Wall -Wextra -Werror -std=gnu99 -O1 -g $(SAN) -Iinclude -o $@ tests/number_test.c

test-number: tests/number_test
	./tests/number_test

# every reply of this repository's verbs with a layout is typed and named in the table, and decodes (#19)
test-reply-args:
	python3 tests/reply_args.py protocol/plugin-hostd-protocol.json

# the protocol's Python client (clients/python/plugin_hostd_client, python3-plugin-hostd-client): NUL framing, split replies,
# timeout, close, and its newline sabotage (plugin-hostd-protocol issue 45: the owner ships the client); then find() on tests/find-cases.json
.PHONY: test-client
test-client:
	python3 tests/client_test.py
	python3 tests/find_test.py

# the client as its consumers get it (issue 45): install-python's two packages staged alone, imported by python3 -I
# with no tree, no plugin-hostd and no installed copy of either package on the path (-S: the interpreter's own site is
# off, so what is under test is the staged tree whatever the host has installed), a command sent and a reply parsed; then the sabotage of each way out
.PHONY: test-client-installed
test-client-installed:
	@set -e; tmp=$$(mktemp -d); trap 'rm -rf $$tmp' EXIT; \
	$(MAKE) --no-print-directory install-python install-contract DESTDIR=$$tmp PYTHON3_SITELIB=/site >/dev/null; \
	export PLUGIN_HOSTD_PROTOCOL_TABLE=$(CURDIR)/protocol/plugin-hostd-protocol.json \
	  PLUGIN_HOSTD_PROTOCOL_DATADIR=$$tmp$(DATADIR) OMX_CONTRACT_PATH=$$tmp$(CONTRACTDIR):$(CONTRACTDIR); \
	(cd $$tmp && python3 -I -S $(CURDIR)/tests/client_installed_test.py $$tmp/site $(CURDIR)); \
	sh tests/client-installed-sabotage.sh $$tmp/site

# the Python client and codec refuse a NUL at their doors, and the sabotage that turns each off
.PHONY: test-nul
test-nul:
	python3 tests/nul_refusal_test.py
	sh tests/nul-sabotage.sh

# the protocol's codec (clients/python/plugin_hostd_protocol, python3-plugin-hostd-protocol) on its fixtures, reading the
# table of this tree and the vocabulary and catalogs this tree stages as install-contract installs them (issue 46)
.PHONY: test-codec
test-codec:
	@set -e; tmp=$$(mktemp -d); trap 'rm -rf $$tmp' EXIT; \
	$(MAKE) --no-print-directory install-contract DESTDIR=$$tmp >/dev/null; \
	PLUGIN_HOSTD_PROTOCOL_TABLE=protocol/plugin-hostd-protocol.json PLUGIN_HOSTD_PROTOCOL_DATADIR=$$tmp$(DATADIR) \
	  OMX_CONTRACT_PATH=$$tmp$(CONTRACTDIR):$(CONTRACTDIR) python3 tests/codec_test.py; \
	PLUGIN_HOSTD_PROTOCOL_TABLE=protocol/plugin-hostd-protocol.json PLUGIN_HOSTD_PROTOCOL_DATADIR=$$tmp$(DATADIR) \
	  OMX_CONTRACT_PATH=$$tmp$(CONTRACTDIR):$(CONTRACTDIR) python3 tests/client_codec_test.py; \
	PLUGIN_HOSTD_PROTOCOL_TABLE=protocol/plugin-hostd-protocol.json PLUGIN_HOSTD_PROTOCOL_DATADIR=$$tmp$(DATADIR) \
	  OMX_CONTRACT_PATH=$$tmp$(CONTRACTDIR):$(CONTRACTDIR) sh tests/client-codec-sabotage.sh; \
	PLUGIN_HOSTD_PROTOCOL_TABLE=protocol/plugin-hostd-protocol.json PLUGIN_HOSTD_PROTOCOL_DATADIR=$$tmp$(DATADIR) \
	  OMX_CONTRACT_PATH=$$tmp$(CONTRACTDIR):$(CONTRACTDIR) sh tests/pack-place-sabotage.sh

# which refusals are transient: a property of the code in contract.d/plugin-hostd-protocol/plugin-hostd-protocol.json, in the table and the rendered header (#23)
test-transient-codes:
	python3 tests/transient_codes.py protocol/plugin-hostd-protocol.json contract.d/plugin-hostd-protocol/plugin-hostd-protocol.json include/plugin-hostd-protocol/vocabulary.h

# the JSON's surface section is what cc makes of the headers (CSD-08): every listed name in it, a sample probed by a
# compiled program and held equal, and a value moved in a copy found (tests/surface_test.py)
.PHONY: test-surface
test-surface: $(GEN)
	python3 tests/surface_test.py $(GEN)

# the default search paths name the folders distributions install plugins in (plugin-hostd#82)
# the files of this tree that may spell the lists: the declaration, its render, the table and doc rendered from the header's
# defaults, the tests that hold them, the release prose
SEARCH_PATHS_SKIP = $(addprefix --skip ,contract.d/search-paths include/plugin-hostd-protocol/search_paths.h protocol/ doc/protocol.md \
    tests/search_paths_test.py debian/changelog packaging/plugin-hostd-protocol.spec)
test-search-paths:
	python3 tests/search_paths_test.py
	python3 tools/search-paths-ratchet.py --self-test
	python3 tools/search-paths-ratchet.py $(SEARCH_PATHS_SKIP) .
	# installed, outside this tree, it reads the domain OMX_CONTRACT_PATH holds (the consumers' run): its self-test there,
	# and a domain that is not there refused rather than read as no list
	@rm -rf build/sp-ratchet && mkdir -p build/sp-ratchet/share build/sp-ratchet/contract
	cp tools/search-paths-ratchet.py build/sp-ratchet/share/
	cp -r contract.d/search-paths build/sp-ratchet/contract/
	OMX_CONTRACT_PATH=/nowhere:$(abspath build/sp-ratchet/contract) python3 build/sp-ratchet/share/search-paths-ratchet.py --self-test
	! python3 build/sp-ratchet/share/search-paths-ratchet.py --domain build/sp-ratchet/nowhere.json . 2>/dev/null

# the property verbs in the daemon's tables and the grammar (omx-clap#15)
test-property-rows:
	python3 tests/property_rows_test.py

test-verb-table:
	python3 tests/verb_table.py
	python3 tests/verb_table_sabotage.py
	python3 tests/scenario_verbs.py

# the default lv2_worker is omx-clap-host: mod-host runs an LV2 plugin only when lv2_worker or lv2_worker_set names it
test-default-lv2-worker:
	python3 tests/default_lv2_worker.py protocol/plugin-hostd.json

# the descriptions store's ask is set by ask_unknown: auto (the default), 1 or 0, declared once in the JSON
test-ask-unknown:
	python3 tests/ask_unknown_setting.py protocol/plugin-hostd.json

# mod-host.json follows its headers: a moved verb, code or message in a scratch copy moves the JSON
test-mod-host-json:
	python3 tests/mod_host_json.py include/plugin-hostd-protocol

# every code this repository owns has its source sentence, and its Catalan in catalogs/ca.json (tests/code_text.py);
# test-code-text-sabotage takes each rule out in a scratch copy
test-code-text:
	python3 tests/code_text.py contract.d/plugin-hostd-protocol/plugin-hostd-protocol.json protocol/plugin-hostd-protocol.json catalogs/ca.json

test-code-text-sabotage:
	sh tests/code-text-sabotage.sh

# each generated file and each declaration it is written from, changed in a scratch copy of the tree: the checks above
# must fail on each (tests/generated-sabotage.sh)
test-generated-sabotage:
	sh tests/generated-sabotage.sh

# The checks that need tools a package build does not: run by CI (.github/workflows/ci.yml, job protocol).
#   check-rendered   the two rendered headers are what omx-contract renders from this tree's domains
#                    plugin-hostd-protocol, host and hosting-verb (contract.d), nothing of plugin-db's (#163);
#                    test-rendered-sabotage holds it to failing. A contract directory named first on OMX_CONTRACT_PATH
#                    outranks the installed one
#   check-contract-dir  that staged package validates with the installed contract directory
#   check-schema     protocol/plugin-hostd.json against its schema (python3-jsonschema)
#   test-grammar     the grammar against the scenario corpus, the golden transcript and the table (python abnf)
OMX_CONTRACT ?= omx-contract
PYTHON ?= python3
# the domains this package's contract is (no data file, no owner manifest): the words of the protocol, the host words its
# verbs answer with (host), the hosts a verb names (hosting-verb), the probe's, the pin's and the estimate's. host and
# hosting-verb are this package's because the release chain publishes it before omx-clap-core, which reads them (#67)
CONTRACT_DOMAINS = plugin-hostd-protocol host hosting-verb probe pin estimate identity search-paths resource
CONTRACTDIR = $(or $(shell $(PKG_CONFIG) --variable=contractdir omx-contract 2>/dev/null),$(DATADIR)/omx-contract/contract.d)
INSTALL_CONTRACT_DIR = $(firstword $(wildcard $(shell $(PKG_CONFIG) --variable=datadir omx-contract 2>/dev/null)/install-contract-dir.sh) $(wildcard $(OMX_CONTRACT_DIR)/tools/install-contract-dir.sh))

check-protocol-tools: check-rendered test-rendered-sabotage check-schema test-grammar check-contract-dir test-abnf-corpus test-code-text-sabotage test-served-render-ci test-verb-hosts test-resource-domain

# HOSTING_VERB_HOSTS of the domain hosting-verb is exactly the three golden hosts, each with its word and text, with its
# sabotage arms (tests/hosting-verb-hosts-check.mjs, which moved here with the item, ruling R5); node, as omx-contract's
# command this target already runs
# the resource domain is omx-contract's data/resource-profile.json and its catalogs' RESOURCE_* entries moved here word for
# word (W12), held against the golden frozen at omx-contract a027e6b2; the self-test
# perturbs a scratch copy eight ways and wants each refused
.PHONY: test-resource-domain
test-resource-domain:
	python3 tests/resource_domain_test.py --self-test

.PHONY: test-verb-hosts
test-verb-hosts:
	node tests/hosting-verb-hosts-check.mjs --self-test contract.d/hosting-verb/hosting-verb.json

# this package's domains as omx-contract's script installs a domain, <contractdir>/<domain>/, and no owner manifest: the
# domain plugin-hostd-protocol is named after this package, and omx-contract's reader reads a domain as the package of its
# name; the contract directory has no schema-major level (omx-contract 0.23.0), every domain is <contractdir>/<domain>/;
# plugin-db's domains are installed the same way (ruling V16, 2026-11-23)
install-contract:
	@test -n "$(INSTALL_CONTRACT_DIR)" || { echo "install-contract: no install-contract-dir.sh: install omx-contract-devel (its --domain mode names the installing package), or set OMX_CONTRACT_DIR to a checkout" >&2; exit 1; }
	for d in $(CONTRACT_DOMAINS); do sh $(INSTALL_CONTRACT_DIR) --domain contract.d/$$d $(DESTDIR)$(CONTRACTDIR) $(NAME) || exit 1; done
	install -d $(DESTDIR)$(DATADIR)/$(NAME)/catalogs
	install -m 644 catalogs/*.json $(DESTDIR)$(DATADIR)/$(NAME)/catalogs/

# The installed omx-contract package less the files whose every item a domain here now declares (tools/moving-in.py:
# the resource profile, W12), staged at $$tmp/shadow ahead of the installed directory,
# so a read of the whole directory finds one home per item while the served omx-contract still carries its copy. Empty,
# and so the installed package itself, once omx-contract has dropped them.
CONTRACT_SHADOW = mkdir -p $$tmp/shadow; mx=; \
	if [ -d $(CONTRACTDIR)/omx-contract ]; then mx=$$(python3 tools/moving-in.py $(CONTRACTDIR) contract.d); fi; \
	if [ -n "$$mx" ]; then echo "$@: the served omx-contract's $$(echo $$mx) left out: their items are this package's"; \
	  sh $(INSTALL_CONTRACT_DIR) -x MANIFEST.json $$(for f in $$mx; do printf -- '-x %s ' "$$f"; done) omx-contract \
	    "$$($(PKG_CONFIG) --modversion omx-contract)" $(CONTRACTDIR)/omx-contract $$tmp/shadow data >/dev/null; fi
CONTRACT_READ_PATH = $$tmp$(CONTRACTDIR):$$tmp/shadow$(if $(OMX_CONTRACT_PATH),:$(OMX_CONTRACT_PATH)):$(CONTRACTDIR)

# the staged package validates together with the installed contract directory; an absent omx-contract is red
check-contract-dir:
	@command -v $(OMX_CONTRACT) >/dev/null || { echo "$@: no $(OMX_CONTRACT) command: install omx-contract" >&2; exit 1; }
	@set -e; tmp=$$(mktemp -d); trap 'rm -rf $$tmp' EXIT; \
	$(MAKE) --no-print-directory install-contract DESTDIR=$$tmp >/dev/null; $(CONTRACT_SHADOW); \
	OMX_CONTRACT_PATH=$(CONTRACT_READ_PATH) $(OMX_CONTRACT) validate --installed --catalogs catalogs

# the catalogs through omx-contract's release gate (translate --check, 3.16.0): every listed language has its catalog,
# no key is missing and no entry is stale. The contract is staged as check-contract-dir stages it (#15). The words are the domain plugin-hostd-protocol (V16), named
# after the package that owns it, so the --package translate keeps the items of is the domain (ruling V16, 2026-11-23).
# The domains host and hosting-verb carry their own catalogs (contract.d/<domain>/catalogs, installed with each), held the
# same way; hosting-verb's came from omx-clap-core's catalogs/ with the item (ruling R5), word for word, and resource's
# from omx-contract's catalogs/ with its items (W12), read beside the served omx-contract less its copy (CONTRACT_SHADOW).
check-catalogs:
	@set -e; tmp=$$(mktemp -d); trap 'rm -rf $$tmp' EXIT; \
	$(MAKE) --no-print-directory install-contract DESTDIR=$$tmp >/dev/null; $(CONTRACT_SHADOW); \
	OMX_CONTRACT_PATH=$(CONTRACT_READ_PATH) $(OMX_CONTRACT) translate --check --installed --catalogs catalogs --package plugin-hostd-protocol; \
	OMX_CONTRACT_PATH=$(CONTRACT_READ_PATH) $(OMX_CONTRACT) translate --check --installed --catalogs contract.d/host/catalogs --package host; \
	OMX_CONTRACT_PATH=$(CONTRACT_READ_PATH) $(OMX_CONTRACT) translate --check --installed --catalogs contract.d/hosting-verb/catalogs --package hosting-verb; \
	OMX_CONTRACT_PATH=$(CONTRACT_READ_PATH) $(OMX_CONTRACT) translate --check --installed --catalogs contract.d/resource/catalogs --package resource

# a served contract package that changes the render turns main red when it is served: ci.yml's schedule (#27)
test-served-render-ci:
	python3 tests/served_render_ci.py

# check-rendered must fail on a rendered header changed by hand and on the domain plugin-hostd-protocol not rendered again
test-rendered-sabotage:
	sh tests/rendered-sabotage.sh

render-verbs check-rendered:
	@command -v $(OMX_CONTRACT) >/dev/null || { echo "$@: no $(OMX_CONTRACT) command: install omx-contract" >&2; exit 1; }
	@set -e; \
	OMX_CONTRACT_PATH=$(if $(OMX_CONTRACT_PATH),$(OMX_CONTRACT_PATH):)$(CONTRACTDIR) \
	  $(OMX_CONTRACT) render --target c --package $(NAME) --installed $(foreach d,plugin-hostd-protocol host hosting-verb,--with-domain contract.d/$(d)) --out include $(if $(filter check-rendered,$@),--check)
	@echo "the rendered headers are current"

check-schema:
	python3 tests/protocol_schema.py protocol/plugin-hostd.json protocol/plugin-hostd.schema.json

# The reply shapes (doc/reply-shapes.md): shapes/reply_<verb>.schema.json, one per typed reply of the table, held to the
# table and to the replies themselves (test-reply-shapes, python3-jsonschema), and their TypeScript render, ts/shapes/,
# the one omx-contract's `render --target ts --shapes` writes with its pinned json-schema-to-typescript, committed and
# published as @openmixer/plugin-hostd-protocol. OMX_CONTRACT_DIR is a checkout of Open-Mixer/omx-contract with `npm ci`
# run in it (the generator is a dev dependency there, never an installed command).
#   test-reply-shapes     the schemas against the table, the golden transcript and a sample of every reply form
#   render-shapes         writes ts/shapes/ from shapes/
#   check-shapes-render   ts/shapes/ is what render-shapes writes, byte for byte
#   test-shapes-sabotage  each of the above is red on the fault it guards
#   test-ts-package       the packed npm package as a consumer imports it, compiled strict
test-reply-shapes:
	$(PYTHON) tests/reply_shapes.py protocol/plugin-hostd-protocol.json shapes tests/golden/plugin-hostd-protocol.txt

render-shapes check-shapes-render:
	@test -f "$(OMX_CONTRACT_DIR)/bin/omx-contract.mjs" || { echo "$@: set OMX_CONTRACT_DIR to a checkout of Open-Mixer/omx-contract with npm ci run in it" >&2; exit 1; }
	node "$(OMX_CONTRACT_DIR)/bin/omx-contract.mjs" render --target ts --shapes --shapes-dir shapes --out ts $(if $(filter check-shapes-render,$@),--check)

test-shapes-sabotage:
	PYTHON=$(PYTHON) MAKE=$(MAKE) sh tests/shapes-sabotage.sh

# npm pack, the tarball as a dependency, a strict TypeScript file importing the types by the package's exports
test-ts-package:
	sh tests/ts-package.sh

# the TypeScript client (doc/ts-client.md): one TypeScript encoder, the codec (#106); the transport and curvePoints over the
# codec, built with its locked toolchain, reading the table of this tree; find() on tests/find-cases.json, the cases of the Python client
test-ts-client:
	node --test tests/one_ts_encoder_test.mjs
	npm --prefix clients/typescript/codec ci --no-audit --no-fund && npm --prefix clients/typescript/codec run build
	node --test tests/ts_client_test.mjs tests/find_test.mjs

# the table-driven TypeScript codec (clients/typescript/codec, the package's `.` export, moved from plugin-hostd's clients/ts):
# built with its locked toolchain, then run on clients/fixtures/codec.json, the file the Python codec runs on, reading the
# table of this tree and the vocabulary and catalogs this tree stages, as test-codec does. GroupingReason and RETRY_REASONS are
# held to the 17 golden reasons (clients/fixtures/grouping-reasons.txt)
.PHONY: test-ts-codec
test-ts-codec:
	@set -e; tmp=$$(mktemp -d); trap 'rm -rf $$tmp' EXIT; \
	$(MAKE) --no-print-directory install-contract DESTDIR=$$tmp >/dev/null; \
	npm --prefix clients/typescript/codec ci --no-audit --no-fund; npm --prefix clients/typescript/codec run build; \
	PLUGIN_HOSTD_PROTOCOL_TABLE=$(abspath protocol/plugin-hostd-protocol.json) PLUGIN_HOSTD_PROTOCOL_DATADIR=$$tmp$(DATADIR) \
	  OMX_CONTRACT_PATH=$$tmp$(CONTRACTDIR):$(CONTRACTDIR) npm --prefix clients/typescript/codec test

# The npm package as a Node consumer meets it installed (nodejs-plugin-hostd-protocol, the RPM and the deb): the tree
# `npm pack` packs, unpacked under $(NODEDIR)/@openmixer/plugin-hostd-protocol, where the console's package build links
# its installed @openmixer packages from (/usr/lib/node_modules/@openmixer/<name>, as plugin-qualify's), with the codec
# built first (build-node: its locked toolchain, `npm ci`). Its @openmixer/omx-contract is the omx-contract package's
# tree, $(OMX_CONTRACT_LIB) (/usr/lib/omx-contract), linked as node_modules/@openmixer/omx-contract, never a copy of the registry's.
#   build-node            the codec's dist/, with its locked toolchain
#   install-node          the packed tree into $(DESTDIR)$(NODEDIR); refused by name when the codec is not built
#   test-node-installed   install-node staged alone, then tests/node_installed_test.mjs over it: the bare name and
#                         ./client resolve and every codec vector is met, reading this tree's table and contract
NODEDIR ?= $(PREFIX)/lib/node_modules
# omx-contract's own tree, as its pkg-config file names it (clidir), else where its package puts it
OMX_CONTRACT_LIB ?= $(or $(shell $(PKG_CONFIG) --variable=clidir omx-contract 2>/dev/null),$(PREFIX)/lib/omx-contract)
NODE_PKG = @openmixer/plugin-hostd-protocol
.PHONY: build-node install-node test-node-installed
build-node:
	npm --prefix clients/typescript/codec ci --no-audit --no-fund
	npm --prefix clients/typescript/codec run build

install-node:
	@for f in index.js index.d.ts cli.js; do test -f clients/typescript/codec/dist/$$f || { echo "install-node: no clients/typescript/codec/dist/$$f: run make build-node first" >&2; exit 1; }; done
	@set -e; tmp=$$(mktemp -d); trap 'rm -rf $$tmp' EXIT; \
	npm pack --silent --ignore-scripts --pack-destination $$tmp . >/dev/null; \
	d=$(DESTDIR)$(NODEDIR)/$(NODE_PKG); rm -rf $$d; install -d $$d; \
	tar -xzf $$tmp/openmixer-plugin-hostd-protocol-*.tgz --no-same-owner --strip-components=1 -C $$d; \
	chmod -R u+rwX,go+rX,go-w $$d; \
	find $$d -path $$d/node_modules -prune -o -type f -exec sh -c 'for f; do [ "$$(head -c2 "$$f")" = "#!" ] && chmod 0755 "$$f"; done; :' sh {} +; : INSTALL-MODE-MARK; \
	install -d $$d/node_modules/@openmixer; ln -sfn $(OMX_CONTRACT_LIB) $$d/node_modules/@openmixer/omx-contract

test-node-installed:
	@set -e; tmp=$$(mktemp -d); trap 'rm -rf $$tmp' EXIT; \
	$(MAKE) --no-print-directory install-node install-contract DESTDIR=$$tmp >/dev/null; \
	node tests/node_installed_test.mjs $$tmp$(NODEDIR) --table $(CURDIR)/protocol/plugin-hostd-protocol.json \
	  --contract-dirs $$tmp$(CONTRACTDIR):$(CONTRACTDIR) --datadir $$tmp$(DATADIR)

test-grammar:
	$(PYTHON) tests/grammar_test.py
	PYTHON=$(PYTHON) sh tests/grammar-sabotage.sh

# VERSION, the spec's Version and the newest debian/changelog entry say the same (the shared DEB workflow
# stamps an untagged build 0.1.0~git<sha> and a staged one <version>+git<sha>: only the leading version is compared)
version-check:
	@spec=$$(sed -n 's/^Version: *//p' packaging/$(NAME).spec); \
	deb=$$(sed -n '1s/^[^(]*(\([0-9][0-9.]*\).*/\1/p' debian/changelog); \
	npm=$$(sed -n 's/^  "version": *"\([^"]*\)".*/\1/p' package.json); \
	test "$$spec" = "$(VERSION)" && test "$$deb" = "$(VERSION)" && test "$$npm" = "$(VERSION)" \
	    || { echo "VERSION $(VERSION), spec $$spec, debian/changelog $$deb, package.json $$npm"; exit 1; }; \
	echo "version $(VERSION) in VERSION, the spec, debian/changelog and package.json"

# ---------------------------------------------------------------------------------------------------------------------
# libFuzzer harnesses (fuzz/README.md), built with clang: `make fuzz`, `make fuzz-run FUZZ_TIME=60`
FUZZ_CC        ?= clang
FUZZ_BUILD     ?= build/fuzz
FUZZ_TIME      ?= 60
FUZZ_HARNESSES := protocol dispatch scenario session
FUZZ_BINS      := $(FUZZ_HARNESSES:%=$(FUZZ_BUILD)/fuzz_%)
FUZZ_CFLAGS    := -O1 -g -std=gnu99 -D_GNU_SOURCE -fno-omit-frame-pointer -fsanitize=fuzzer,address,undefined \
                  -fno-sanitize-recover=undefined
FUZZ_SRCS      := src/protocol.c src/utils.c fuzz/socket_fuzz.c src/host-dispatch.c src/host-curve.c src/host-scenario.c

$(FUZZ_BUILD)/fuzz_%: fuzz/fuzz_%.c fuzz/fuzz.h $(FUZZ_SRCS)
	@mkdir -p $(FUZZ_BUILD)
	$(FUZZ_CC) $(FUZZ_CFLAGS) $(INCS) -o $@ $< $(FUZZ_SRCS) -lpthread -lm

fuzz: $(FUZZ_BINS)

fuzz-run: fuzz
	FUZZ_BUILD=$(FUZZ_BUILD) FUZZ_TIME=$(FUZZ_TIME) sh fuzz/run.sh $(FUZZ_HARNESSES)

fuzz-corpus:
	sh fuzz/gen-corpus.sh fuzz/corpus

# the committed seed corpus is what fuzz/gen-corpus.sh writes from the tree's own files (#33): a change to
# tests/host-scenarios.txt or the generator that is not followed by make fuzz-corpus is red in its own pull request
fuzz-corpus-check:
	@set -e; tmp=$$(mktemp -d); trap 'rm -rf $$tmp' EXIT; \
	sh fuzz/gen-corpus.sh $$tmp/corpus; \
	diff -r $$tmp/corpus fuzz/corpus || { echo "fuzz/corpus is not what fuzz/gen-corpus.sh writes: run make fuzz-corpus"; exit 1; }; \
	echo "the seed corpus is current"

# the seeds generated from the grammar (tools/abnf-corpus.py, python's abnf module): fuzz-run adds them to each
# harness's corpus. check-generated fails when the grammar changed since they were written; test-abnf-corpus (in
# check-protocol-tools) writes them again and compares
ABNF_CORPUS = fuzz/corpus-abnf
fuzz-abnf-corpus:
	$(PYTHON) tools/abnf-corpus.py $(ABNF_CORPUS)

test-abnf-corpus:
	$(PYTHON) tools/abnf-corpus.py --check $(ABNF_CORPUS)

# every record's text is once on the line it names (fuzz/record-lines.sh): no compiler, so make test holds it, and a
# change to src/ that moves a recorded line is red in its own pull request, not first at the tag's make fuzz-records
.PHONY: test-fuzz-record-lines
test-fuzz-record-lines:
	sh fuzz/record-lines.sh

# every harness links and exits 0 on every seed of its corpus (fuzz/corpus and the grammar's fuzz/corpus-abnf) in the
# ordinary build: $(CC), no libFuzzer, no sanitizer, fuzz/seed-driver.c as its main(), run from the build directory (the
# scenario harness writes its scratch file where it runs). This is what a pull request's
# make test runs; a harness whose expectation disagrees with the library on a committed seed, as fuzz_dispatch did on
# extra-7 and scenario-38 at the v0.22.2 tag (#223), is red here and not first at the
# tag's fuzz workflow. The sanitizers and the mutants stay with make fuzz-run, fuzz-records and fuzz-sabotage.
FUZZ_SEED_BUILD := build/fuzz-seeds
.PHONY: test-fuzz-seeds
test-fuzz-seeds:
	@set -e; mkdir -p $(FUZZ_SEED_BUILD); for h in $(FUZZ_HARNESSES); do \
	  $(CC) -O1 -g -std=gnu99 -D_GNU_SOURCE -Werror=implicit-function-declaration $(INCS) -Ifuzz -o $(FUZZ_SEED_BUILD)/fuzz_$$h \
	      fuzz/fuzz_$$h.c fuzz/seed-driver.c $(FUZZ_SRCS) -lpthread -lm; \
	  seeds=$$(find $(CURDIR)/fuzz/corpus/$$h $(CURDIR)/fuzz/corpus-abnf/$$h -type f 2>/dev/null | sort); \
	  [ -n "$$seeds" ] || { echo "test-fuzz-seeds: RED -- fuzz_$$h has no seed"; exit 1; }; \
	  (cd $(FUZZ_SEED_BUILD) && ./fuzz_$$h $$seeds) >$(FUZZ_SEED_BUILD)/$$h.log 2>&1 || \
	      { cat $(FUZZ_SEED_BUILD)/$$h.log; echo "test-fuzz-seeds: RED -- fuzz_$$h did not exit 0 on every seed"; exit 1; }; \
	  echo "fuzz_$$h: $$(tail -1 $(FUZZ_SEED_BUILD)/$$h.log)"; \
	done
	@echo "ok   every fuzz harness links and exits 0 on every seed of its corpus"

# each fuzz/sabotage/ patch is a one-line bug the check_<property> it names must catch, and only that one
fuzz-sabotage:
	FUZZ_BUILD=$(FUZZ_BUILD) MAKE="$(MAKE)" sh fuzz/sabotage.sh

# every check's comment names a one-line change and the seed on which that check aborts, or why it is not a property;
# each change is applied alone to the plain harness (fuzz/records.sh)
fuzz-records:
	FUZZ_BUILD=$(FUZZ_BUILD) FUZZ_CC=$(FUZZ_CC) FUZZ_SRCS="$(FUZZ_SRCS)" FUZZ_INCS="$(INCS)" sh fuzz/records.sh

# the coverage witness: the same harnesses without sanitizers, instrumented for llvm-cov, each run once over its seed
# corpus (-runs=0 executes the corpus and nothing else), held to fuzz/coverage-floor.txt (fuzz/coverage.sh)
FUZZ_COV_BUILD := $(FUZZ_BUILD)/cov
FUZZ_COV_FLAGS := -O0 -g -std=gnu99 -D_GNU_SOURCE -fprofile-instr-generate -fcoverage-mapping
LLVM_COV       ?= llvm-cov
LLVM_PROFDATA  ?= llvm-profdata

$(FUZZ_COV_BUILD)/fuzz_%: fuzz/fuzz_%.c fuzz/fuzz.h $(FUZZ_SRCS)
	@mkdir -p $(FUZZ_COV_BUILD)
	$(FUZZ_CC) $(FUZZ_COV_FLAGS) -fsanitize=fuzzer $(INCS) -o $@ $< $(FUZZ_SRCS) -lpthread -lm

fuzz-coverage: $(FUZZ_HARNESSES:%=$(FUZZ_COV_BUILD)/fuzz_%)
	@set -e; for h in $(FUZZ_HARNESSES); do \
	  rm -f $(FUZZ_COV_BUILD)/$$h.profraw; \
	  LLVM_PROFILE_FILE=$(FUZZ_COV_BUILD)/$$h.profraw $(FUZZ_COV_BUILD)/fuzz_$$h -runs=0 fuzz/corpus/$$h/ \
	      >$(FUZZ_COV_BUILD)/$$h.log 2>&1 || \
	    { cat $(FUZZ_COV_BUILD)/$$h.log; echo "fuzz-coverage: fuzz_$$h failed on its own corpus"; exit 1; }; \
	  $(LLVM_PROFDATA) merge -sparse $(FUZZ_COV_BUILD)/$$h.profraw -o $(FUZZ_COV_BUILD)/$$h.profdata; \
	done
	@LLVM_COV=$(LLVM_COV) sh fuzz/coverage.sh $(FUZZ_COV_BUILD) $(FUZZ_HARNESSES)

clean:
	rm -rf src/*.o $(LIB_SO) $(LIB_SONAME) $(LIB_FILE) $(TEST_PROGS) build

.PHONY: test-no-fedora44 gen check-generated protocol-doc check-protocol-doc test-verb-table test-transient-codes test-search-paths test-property-rows test-mod-host-json test-generated-sabotage test-default-lv2-worker test-ask-unknown test-served-render-ci test-served-floor served-floor test-rpm-name-on-debian \
        check-protocol-tools install-contract check-contract-dir render-verbs check-rendered test-rendered-sabotage \
        check-schema test-grammar test-code-text test-code-text-sabotage test-reply-shapes render-shapes check-shapes-render test-shapes-sabotage test-ts-package test-ts-client
.PHONY: all install test test-protocol test-protocol-commands test-utils test-socket test-socket-conformance test-socket-conformance-sabotage test-bind test-golden test-decimal-point test-home \
        test-golden-modhost golden-update golden-modhost test-fixes test-fixes-sabotage test-forms test-node-group test-forms-sabotage test-hello test-runner test-hello-sabotage test-bind-sabotage test-install test-abi \
        abi-symbols abi-stage abi-baseline abi-check version-check fuzz fuzz-run fuzz-corpus fuzz-corpus-check fuzz-abnf-corpus test-abnf-corpus fuzz-sabotage fuzz-records fuzz-coverage clean

# the conf keys declare no qualification directory: the daemon reads qualifications through libplugin-qualification-db
TEST_PROGS += tests/conf_keys_test
tests/conf_keys_test: tests/conf_keys_test.c $(PROTOCOL_HEADERS)
	$(CC) -Wall -Wextra -Werror -std=gnu99 -Iinclude -o $@ tests/conf_keys_test.c

test-conf-keys: tests/conf_keys_test
	./tests/conf_keys_test

test: test-conf-keys
.PHONY: test-conf-keys

# the probe words of protocol.h (PHD_PROBE_REASONS, PHD_PROBE_OUTCOMES, PHD_PROBE_STEPS) are generated from the package's
# domain probe (contract.d/probe), meanings included, and held to the 37 golden rows (tests/probe_words_test.py)
.PHONY: test-probe-words
test-probe-words:
	OMX_CONTRACT='$(OMX_CONTRACT)' CC='$(CC)' python3 tests/probe_words_test.py

# the pin words of protocol.h (PHD_PIN_VERDICT_*, PHD_PIN_POOL_*, PHD_PIN_KEY_*, PHD_PIN_CHANGED_* and their lists) are
# generated from the package's domain pin (contract.d/pin), meanings included, and held to the 20 golden rows
# (tests/pin_words_test.py)
# the identity grammar (contract.d/identity: urn:clap:<id>, clap:<path>#<id>): its C face formats and reads every
# clap_* case of clients/fixtures/codec.json as both clients do, and round-trips paths with spaces, '#', '%' and non-ASCII
# and tools/identity-ratchet.py (installed as the pc variable identityratchet) refuses a name built or read by hand here and,
# run by each consumer, there; its --self-test plants each rule and requires it refused
.PHONY: test-identity
test-identity: tests/identity_dump
	IDENTITY_DUMP=tests/identity_dump python3 tests/identity_test.py
	CC='$(CC)' sh tests/identity-sabotage.sh
	python3 tools/identity-ratchet.py --self-test
	python3 tools/identity-ratchet.py --owner .

tests/identity_dump: tests/identity_dump.c include/plugin-hostd-protocol/surface.h
	$(CC) $(CFLAGS) -Werror -Iinclude -o $@ $<

.PHONY: test-pin-words
test-pin-words:
	OMX_CONTRACT='$(OMX_CONTRACT)' CC='$(CC)' python3 tests/pin_words_test.py

# the parameter scales of protocol.h (PHD_PARAM_SCALES) are generated from omx-contract's domain param, and held to the
# 3 golden rows (tests/param_scales_test.py); OMX_CONTRACT_PATH names the contract directories the domain is read from
# (tests/fixtures/contract.d until omx-contract 3.21.0 installs it)
.PHONY: test-param-scales
test-param-scales:
	CC='$(CC)' OMX_CONTRACT_PATH='$(CURDIR)/tests/fixtures/contract.d' python3 tests/param_scales_test.py

# GroupingReason and RETRY_REASONS of both clients are written by tools/grouping-reasons.py from plugin-hostd's domain
# plugin-hostd/grouping, and held to the 17 golden reasons (tests/grouping_reasons_test.py, which reads
# tests/fixtures/contract.d, the interface of the domain, until plugin-hostd installs it).
#   grouping-reasons         writes both blocks from the installed domain (OMX_CONTRACT_PATH, then the installed directory)
#   check-grouping-domain    both blocks are what the INSTALLED domain gives; not part of `make test`: plugin-hostd builds against
#                            this package, so the installed plugin-hostd-contract carries the domain only after plugin-hostd's release
# PlacementMode and PlacementReason of both clients are written by tools/placement-words.py from this tree's domain
# plugin-hostd-protocol (make gen; check-generated holds them); the test holds the check red on a changed copy (#216)
.PHONY: test-placement-words
test-placement-words:
	python3 tests/placement_words_test.py

.PHONY: test-grouping-reasons grouping-reasons check-grouping-domain
test-grouping-reasons:
	OMX_CONTRACT_PATH='$(CURDIR)/tests/fixtures/contract.d' python3 tests/grouping_reasons_test.py
grouping-reasons:
	python3 tools/grouping-reasons.py
check-grouping-domain:
	python3 tools/grouping-reasons.py --check

# the insert verdict of estimate (PHD_ESTIMATE_VERDICTS, PHD_ESTIMATE_REASONS, their words and patterns) is generated from
# the package's domain estimate (contract.d/estimate), meanings included, and the reply ends with the two words
# (tests/estimate_words_test.py)
# the words of the protocol are the domain plugin-hostd-protocol (contract.d/plugin-hostd-protocol), read from there by the tools and the codec, and
# data/verbs.json is gone (tests/protocol_domain_test.py)
.PHONY: test-protocol-domain
test-protocol-domain:
	python3 tests/protocol_domain_test.py

# the C renders of this tree's own domains pin, estimate and probe (include/plugin-hostd-protocol/{pin,estimate,probe}_codes.h):
# render-domains writes them, check-domain-renders holds them byte for byte (check-generated runs it). They read this
# tree's contract.d first, then the contract directories render-verbs reads (OMX_CONTRACT_PATH, then the installed
# one): the domain plugin-hostd-protocol names HOST_REPLY_CODES and HOSTING_VERB_HOSTS, which this tree's domains host and
# hosting-verb declare, so the read needs no other package's domain (#67); the installed omx-contract is read less the
# files whose items a domain here now declares (CONTRACT_SHADOW, W12). The same read renders the resource hint carriers
# for this package, which owns the resource domain (W12 D2): $(RESOURCE_HINTS) and $(HINTS_TTL); it needs omx-contract's
# W12 tool (render --target lv2 --package), older tools refuse it
DOMAIN_RENDERS = pin estimate probe
.PHONY: render-domains check-domain-renders test-domain-renders
render-domains check-domain-renders:
	@command -v $(OMX_CONTRACT) >/dev/null || { echo "$@: no $(OMX_CONTRACT) command: install omx-contract" >&2; exit 1; }
	@set -e; tmp=$$(mktemp -d); trap 'rm -rf $$tmp' EXIT; $(if $(wildcard $(CONTRACTDIR)),$(CONTRACT_SHADOW);) \
	for p in $(DOMAIN_RENDERS); do \
	  OMX_CONTRACT_PATH=$(abspath contract.d)$(if $(wildcard $(CONTRACTDIR)),:$$tmp/shadow)$(if $(OMX_CONTRACT_PATH),:$(OMX_CONTRACT_PATH))$(if $(wildcard $(CONTRACTDIR)),:$(CONTRACTDIR)) \
	    $(OMX_CONTRACT) render --target c --package $$p --installed --out include $(if $(filter check-domain-renders,$@),--check); \
	done; \
	for t in c:include lv2:$(dir $(HINTS_TTL)); do \
	  OMX_CONTRACT_PATH=$(abspath contract.d)$(if $(wildcard $(CONTRACTDIR)),:$$tmp/shadow)$(if $(OMX_CONTRACT_PATH),:$(OMX_CONTRACT_PATH))$(if $(wildcard $(CONTRACTDIR)),:$(CONTRACTDIR)) \
	    $(OMX_CONTRACT) render --target $${t%%:*} --package $(NAME) --installed --out $${t#*:} $(if $(filter check-domain-renders,$@),--check); \
	done

# check-domain-renders resolves the domain plugin-hostd-protocol's HOST_REPLY_CODES in this tree's domain host, with or
# without an installed contract directory, and refuses it by name in a copy of the tree without that domain
test-domain-renders:
	sh tests/domain-renders-test.sh

.PHONY: test-estimate-words
test-estimate-words:
	OMX_CONTRACT='$(OMX_CONTRACT)' CC='$(CC)' python3 tests/estimate_words_test.py

# The contract ratchet (omx-contract's omx-contract-ratchet, docs/contract-ratchet.md there; never a copy here, #259): every
# function of the tree a change touches, internal ones too, states PRE: and POST: (or doxygen's @pre and @post) in its doc
# comment and checks both, and a C struct that keeps state says its invariant and checks it;
# judged against the merge base with devel (CONTRACT_BASE=<ref> names another), so only touched code is held to it and
# nothing is rewritten in bulk. OMX_CONTRACT_RATCHET=<command> runs another build of the tool.
OMX_CONTRACT_RATCHET ?= omx-contract-ratchet
.PHONY: contract-ratchet
contract-ratchet:
	$(OMX_CONTRACT_RATCHET) --self-test
	$(OMX_CONTRACT_RATCHET) .
