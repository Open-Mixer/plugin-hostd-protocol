// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Pau Aliagas <linuxnow@gmail.com>
#ifndef PLUGIN_HOSTD_PROTOCOL_RESOURCE_HINTS_H
#define PLUGIN_HOSTD_PROTOCOL_RESOURCE_HINTS_H
/*
 * GENERATED: DO NOT EDIT BY HAND.
 * Produced by `omx-contract render --target c --package plugin-hostd-protocol` from RESOURCE_HINTS (contract.d/resource/resource.json, docs/resource-hints.md):
 * the CLAP extension org.openmixer.resource-hints.draft/0 and the factory org.openmixer.resource-hints-factory.draft/0, the hints a plugin declares about its own footprint,
 * the factory's by plugin id before any instance exists. A hint is a claim:
 * plugin-qualify measures the same resource and a declared figure the measurement does not bear out is a finding.
 */

/** @file
 * @brief The CLAP extension org.openmixer.resource-hints.draft/0: the hints a plugin declares about its own footprint, one bit and one member each. */

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#ifndef CLAP_ABI
#define CLAP_ABI
#endif

struct clap_plugin;

/** The extension id, as a plugin's get_extension is asked for it. */
#define OMX_CLAP_EXT_RESOURCE_HINTS_DRAFT "org.openmixer.resource-hints.draft/0"

/** The factory id, as a plugin entry's get_factory is asked for it: the same hints by plugin id, no instance created. */
#define OMX_CLAP_RESOURCE_HINTS_FACTORY_ID_DRAFT "org.openmixer.resource-hints-factory.draft/0"

/** One bit of `declared` per hint, in the order of RESOURCE_HINTS. */
#define OMX_RESOURCE_HINT_FOOTPRINT_AT_REST (1u << 0) ///< The memory one instance holds at rest, once activated and idle, with no note playing. (bytes)
#define OMX_RESOURCE_HINT_FOOTPRINT_PER_VOICE (1u << 1) ///< The memory each voice adds while it plays, for an instrument. (bytes)
#define OMX_RESOURCE_HINT_SHARED_LOAD (1u << 2) ///< The one-time load every instance of the plugin shares, counted once however many are instantiated. (bytes)
#define OMX_RESOURCE_HINT_THREADS_SPAWNED (1u << 3) ///< The threads the plugin starts itself, apart from any it asks the host pool for. (count)
#define OMX_RESOURCE_HINT_STREAMS_FROM_DISK (1u << 4) ///< Whether the plugin reads from disk while it processes. (flag)
#define OMX_RESOURCE_HINT_OPENS_SOCKETS (1u << 5) ///< Whether the plugin opens any socket. (flag)
#define OMX_RESOURCE_HINT_ACTIVATE_TIME (1u << 6) ///< The wall time of activate and the first block the plugin expects. (ms)

/** The number of hints. */
#define OMX_RESOURCE_HINT_COUNT 7u

/** The hints of a plugin. A member whose bit of `declared` is clear is unknown, never zero. */
typedef struct omx_resource_hints
{
    uint32_t declared; ///< The OMX_RESOURCE_HINT_ bits of the hints the plugin states.
    uint64_t footprint_at_rest; ///< The memory one instance holds at rest, once activated and idle, with no note playing. (bytes)
    uint64_t footprint_per_voice; ///< The memory each voice adds while it plays, for an instrument. (bytes)
    uint64_t shared_load; ///< The one-time load every instance of the plugin shares, counted once however many are instantiated. (bytes)
    uint32_t threads_spawned; ///< The threads the plugin starts itself, apart from any it asks the host pool for. (count)
    bool streams_from_disk; ///< Whether the plugin reads from disk while it processes. (flag)
    bool opens_sockets; ///< Whether the plugin opens any socket. (flag)
    uint32_t activate_time; ///< The wall time of activate and the first block the plugin expects. (ms)
} omx_resource_hints_t;

/** The org.openmixer.resource-hints.draft/0 extension a plugin offers. */
typedef struct omx_clap_plugin_resource_hints
{
    /** [main-thread] Fills `hints`; false when the plugin has none to state. */
    bool (CLAP_ABI *get)(const struct clap_plugin *plugin, omx_resource_hints_t *hints);
} omx_clap_plugin_resource_hints_t;

/** The org.openmixer.resource-hints-factory.draft/0 factory a plugin's entry offers: what a host can know of a plugin's cost before it creates one. */
typedef struct omx_clap_resource_hints_factory
{
    /** [main-thread] Fills `hints` for the plugin `plugin_id` names, at `sample_rate` (0 when its figures do not
     * depend on it); false when the id is unknown or that plugin has none to state. */
    bool (CLAP_ABI *get)(const struct omx_clap_resource_hints_factory *factory, const char *plugin_id, double sample_rate,
                         omx_resource_hints_t *hints);
} omx_clap_resource_hints_factory_t;

#ifdef __cplusplus
}
#endif

/* RESOURCE_KINDS (contract.d/resource/resource.json) */
#define OMX_RESOURCE_KINDS_CPU "cpu" ///< The cost per sample at a rate and quantum, its percentile and its tail (plugin-qualification#115).
/** The source sentence (English) of OMX_RESOURCE_KINDS_CPU. */
#define OMX_RESOURCE_KINDS_CPU_TEXT_EN "The cost per sample at a rate and quantum, its percentile and its tail."
#define OMX_RESOURCE_KINDS_MEMORY "memory" ///< The footprint per instance and its growth over a soak (plugin-qualification#114).
/** The source sentence (English) of OMX_RESOURCE_KINDS_MEMORY. */
#define OMX_RESOURCE_KINDS_MEMORY_TEXT_EN "The footprint per instance and its growth over a soak."
#define OMX_RESOURCE_KINDS_SCRATCH_MEMORY "scratch-memory" ///< The memory a plugin asks of its host for its process call.
/** The source sentence (English) of OMX_RESOURCE_KINDS_SCRATCH_MEMORY. */
#define OMX_RESOURCE_KINDS_SCRATCH_MEMORY_TEXT_EN "The memory a plugin asks of its host for its process call."
#define OMX_RESOURCE_KINDS_LATENCY "latency" ///< The frames a plugin delays its output by, per rate and quantum.
/** The source sentence (English) of OMX_RESOURCE_KINDS_LATENCY. */
#define OMX_RESOURCE_KINDS_LATENCY_TEXT_EN "The frames a plugin delays its output by, per rate and quantum."
#define OMX_RESOURCE_KINDS_TAIL "tail" ///< How long a plugin keeps sounding once its input goes silent.
/** The source sentence (English) of OMX_RESOURCE_KINDS_TAIL. */
#define OMX_RESOURCE_KINDS_TAIL_TEXT_EN "How long a plugin keeps sounding once its input goes silent."
#define OMX_RESOURCE_KINDS_VOICES "voices" ///< The notes an instrument plays at once.
/** The source sentence (English) of OMX_RESOURCE_KINDS_VOICES. */
#define OMX_RESOURCE_KINDS_VOICES_TEXT_EN "The notes an instrument plays at once."
#define OMX_RESOURCE_KINDS_STARTUP "startup" ///< The wall time of instantiate, activate and the first block.
/** The source sentence (English) of OMX_RESOURCE_KINDS_STARTUP. */
#define OMX_RESOURCE_KINDS_STARTUP_TEXT_EN "The wall time of instantiate, activate and the first block."
#define OMX_RESOURCE_KINDS_THREADS "threads" ///< The threads a plugin starts and their scheduling class, or the host thread pool it asks for.
/** The source sentence (English) of OMX_RESOURCE_KINDS_THREADS. */
#define OMX_RESOURCE_KINDS_THREADS_TEXT_EN "The threads a plugin starts and their scheduling class, or the host thread pool it asks for."
#define OMX_RESOURCE_KINDS_WORKER "worker" ///< The work a plugin hands to a non-real-time thread of the host.
/** The source sentence (English) of OMX_RESOURCE_KINDS_WORKER. */
#define OMX_RESOURCE_KINDS_WORKER_TEXT_EN "The work a plugin hands to a non-real-time thread of the host."
#define OMX_RESOURCE_KINDS_BLOCK_LENGTH "block-length" ///< The block lengths a plugin accepts.
/** The source sentence (English) of OMX_RESOURCE_KINDS_BLOCK_LENGTH. */
#define OMX_RESOURCE_KINDS_BLOCK_LENGTH_TEXT_EN "The block lengths a plugin accepts."
#define OMX_RESOURCE_KINDS_OPEN_FILES "open-files" ///< The file descriptors a plugin holds after activate, and their growth.
/** The source sentence (English) of OMX_RESOURCE_KINDS_OPEN_FILES. */
#define OMX_RESOURCE_KINDS_OPEN_FILES_TEXT_EN "The file descriptors a plugin holds after activate, and their growth."
#define OMX_RESOURCE_KINDS_DISK_IO "disk-io" ///< The bytes a plugin reads at load and while it processes.
/** The source sentence (English) of OMX_RESOURCE_KINDS_DISK_IO. */
#define OMX_RESOURCE_KINDS_DISK_IO_TEXT_EN "The bytes a plugin reads at load and while it processes."
#define OMX_RESOURCE_KINDS_NETWORK "network" ///< Any socket a plugin opens.
/** The source sentence (English) of OMX_RESOURCE_KINDS_NETWORK. */
#define OMX_RESOURCE_KINDS_NETWORK_TEXT_EN "Any socket a plugin opens."
#define OMX_RESOURCE_KINDS_STATE "state" ///< The size of a plugin's saved state, its save and restore time, and its round trip.
/** The source sentence (English) of OMX_RESOURCE_KINDS_STATE. */
#define OMX_RESOURCE_KINDS_STATE_TEXT_EN "The size of a plugin's saved state, its save and restore time, and its round trip."
/** The number of words of RESOURCE_KINDS. */
#define OMX_RESOURCE_KINDS_COUNT 14u
/** The words of RESOURCE_KINDS in their declared order, as a C initializer list. */
#define OMX_RESOURCE_KINDS_INIT { "cpu", "memory", "scratch-memory", "latency", "tail", "voices", "startup", "threads", "worker", "block-length", "open-files", "disk-io", "network", "state" }
/** Expands `X(code, "word", NAME)` once per word of RESOURCE_KINDS, in order, the code being its place in the order. Every resource a host plans a plugin for: each measured per machine class, judged per host profile, and unknown, never a pass, when it has no figure. */
#define OMX_RESOURCE_KINDS(X) \
    X(0u, "cpu", CPU) X(1u, "memory", MEMORY) X(2u, "scratch-memory", SCRATCH_MEMORY) X(3u, "latency", LATENCY) \
    X(4u, "tail", TAIL) X(5u, "voices", VOICES) X(6u, "startup", STARTUP) X(7u, "threads", THREADS) \
    X(8u, "worker", WORKER) X(9u, "block-length", BLOCK_LENGTH) X(10u, "open-files", OPEN_FILES) X(11u, "disk-io", DISK_IO) \
    X(12u, "network", NETWORK) X(13u, "state", STATE)

/* RESOURCE_UNITS (contract.d/resource/resource.json) */
#define OMX_RESOURCE_UNITS_NS_PER_SAMPLE "nsPerSample" ///< Nanoseconds per sample.
/** The source sentence (English) of OMX_RESOURCE_UNITS_NS_PER_SAMPLE. */
#define OMX_RESOURCE_UNITS_NS_PER_SAMPLE_TEXT_EN "Nanoseconds per sample."
#define OMX_RESOURCE_UNITS_FRAMES "frames" ///< A count of audio frames.
/** The source sentence (English) of OMX_RESOURCE_UNITS_FRAMES. */
#define OMX_RESOURCE_UNITS_FRAMES_TEXT_EN "A count of audio frames."
#define OMX_RESOURCE_UNITS_MS "ms" ///< Milliseconds.
/** The source sentence (English) of OMX_RESOURCE_UNITS_MS. */
#define OMX_RESOURCE_UNITS_MS_TEXT_EN "Milliseconds."
#define OMX_RESOURCE_UNITS_US "us" ///< Microseconds.
/** The source sentence (English) of OMX_RESOURCE_UNITS_US. */
#define OMX_RESOURCE_UNITS_US_TEXT_EN "Microseconds."
#define OMX_RESOURCE_UNITS_S "s" ///< Seconds.
/** The source sentence (English) of OMX_RESOURCE_UNITS_S. */
#define OMX_RESOURCE_UNITS_S_TEXT_EN "Seconds."
#define OMX_RESOURCE_UNITS_BYTES "bytes" ///< Bytes.
/** The source sentence (English) of OMX_RESOURCE_UNITS_BYTES. */
#define OMX_RESOURCE_UNITS_BYTES_TEXT_EN "Bytes."
#define OMX_RESOURCE_UNITS_PLAIN_COUNT "count" ///< A plain count, with no unit.
/** The source sentence (English) of OMX_RESOURCE_UNITS_PLAIN_COUNT. */
#define OMX_RESOURCE_UNITS_PLAIN_COUNT_TEXT_EN "A plain count, with no unit."
#define OMX_RESOURCE_UNITS_RATIO "ratio" ///< A ratio, with no unit.
/** The source sentence (English) of OMX_RESOURCE_UNITS_RATIO. */
#define OMX_RESOURCE_UNITS_RATIO_TEXT_EN "A ratio, with no unit."
#define OMX_RESOURCE_UNITS_FLAG "flag" ///< A yes or a no: one when the plugin does the thing, zero when it does not.
/** The source sentence (English) of OMX_RESOURCE_UNITS_FLAG. */
#define OMX_RESOURCE_UNITS_FLAG_TEXT_EN "A yes or a no: one when the plugin does the thing, zero when it does not."
/** The number of words of RESOURCE_UNITS. */
#define OMX_RESOURCE_UNITS_COUNT 9u
/** The words of RESOURCE_UNITS in their declared order, as a C initializer list. */
#define OMX_RESOURCE_UNITS_INIT { "nsPerSample", "frames", "ms", "us", "s", "bytes", "count", "ratio", "flag" }
/** Expands `X(code, "word", NAME)` once per word of RESOURCE_UNITS, in order, the code being its place in the order. The units a resource figure is given in; an LV2 unit's name where LV2 has one. */
#define OMX_RESOURCE_UNITS(X) \
    X(0u, "nsPerSample", NS_PER_SAMPLE) X(1u, "frames", FRAMES) X(2u, "ms", MS) X(3u, "us", US) \
    X(4u, "s", S) X(5u, "bytes", BYTES) X(6u, "count", PLAIN_COUNT) X(7u, "ratio", RATIO) \
    X(8u, "flag", FLAG)

/* RESOURCE_BASES (contract.d/resource/resource.json) */
#define OMX_RESOURCE_BASES_DECLARED "declared" ///< What the plugin declares about itself.
/** The source sentence (English) of OMX_RESOURCE_BASES_DECLARED. */
#define OMX_RESOURCE_BASES_DECLARED_TEXT_EN "What the plugin declares about itself."
#define OMX_RESOURCE_BASES_MEASURED "measured" ///< What a run measured.
/** The source sentence (English) of OMX_RESOURCE_BASES_MEASURED. */
#define OMX_RESOURCE_BASES_MEASURED_TEXT_EN "What a run measured."
#define OMX_RESOURCE_BASES_PROBE "probe" ///< A count the caller gave the probe.
/** The source sentence (English) of OMX_RESOURCE_BASES_PROBE. */
#define OMX_RESOURCE_BASES_PROBE_TEXT_EN "A count the caller gave the probe."
/** The number of words of RESOURCE_BASES. */
#define OMX_RESOURCE_BASES_COUNT 3u
/** The words of RESOURCE_BASES in their declared order, as a C initializer list. */
#define OMX_RESOURCE_BASES_INIT { "declared", "measured", "probe" }
/** Expands `X(code, "word", NAME)` once per word of RESOURCE_BASES, in order, the code being its place in the order. How a resource figure was known: what the plugin declares, what a run measured, or a count the caller gave the probe. */
#define OMX_RESOURCE_BASES(X) \
    X(0u, "declared", DECLARED) X(1u, "measured", MEASURED) X(2u, "probe", PROBE)

/* RESOURCE_HINTS (contract.d/resource/resource.json) */
#define OMX_RESOURCE_HINTS_FOOTPRINT_AT_REST "footprint-at-rest" ///< The memory one instance holds at rest, once activated and idle, with no note playing.
/** The source sentence (English) of OMX_RESOURCE_HINTS_FOOTPRINT_AT_REST. */
#define OMX_RESOURCE_HINTS_FOOTPRINT_AT_REST_TEXT_EN "The memory one instance holds at rest, once activated and idle, with no note playing."
#define OMX_RESOURCE_HINTS_FOOTPRINT_PER_VOICE "footprint-per-voice" ///< The memory each voice adds while it plays, for an instrument.
/** The source sentence (English) of OMX_RESOURCE_HINTS_FOOTPRINT_PER_VOICE. */
#define OMX_RESOURCE_HINTS_FOOTPRINT_PER_VOICE_TEXT_EN "The memory each voice adds while it plays, for an instrument."
#define OMX_RESOURCE_HINTS_SHARED_LOAD "shared-load" ///< The one-time load every instance of the plugin shares, counted once however many are instantiated.
/** The source sentence (English) of OMX_RESOURCE_HINTS_SHARED_LOAD. */
#define OMX_RESOURCE_HINTS_SHARED_LOAD_TEXT_EN "The one-time load every instance of the plugin shares, counted once however many are instantiated."
#define OMX_RESOURCE_HINTS_THREADS_SPAWNED "threads-spawned" ///< The threads the plugin starts itself, apart from any it asks the host pool for.
/** The source sentence (English) of OMX_RESOURCE_HINTS_THREADS_SPAWNED. */
#define OMX_RESOURCE_HINTS_THREADS_SPAWNED_TEXT_EN "The threads the plugin starts itself, apart from any it asks the host pool for."
#define OMX_RESOURCE_HINTS_STREAMS_FROM_DISK "streams-from-disk" ///< Whether the plugin reads from disk while it processes.
/** The source sentence (English) of OMX_RESOURCE_HINTS_STREAMS_FROM_DISK. */
#define OMX_RESOURCE_HINTS_STREAMS_FROM_DISK_TEXT_EN "Whether the plugin reads from disk while it processes."
#define OMX_RESOURCE_HINTS_OPENS_SOCKETS "opens-sockets" ///< Whether the plugin opens any socket.
/** The source sentence (English) of OMX_RESOURCE_HINTS_OPENS_SOCKETS. */
#define OMX_RESOURCE_HINTS_OPENS_SOCKETS_TEXT_EN "Whether the plugin opens any socket."
#define OMX_RESOURCE_HINTS_ACTIVATE_TIME "activate-time" ///< The wall time of activate and the first block the plugin expects.
/** The source sentence (English) of OMX_RESOURCE_HINTS_ACTIVATE_TIME. */
#define OMX_RESOURCE_HINTS_ACTIVATE_TIME_TEXT_EN "The wall time of activate and the first block the plugin expects."
/** The number of words of RESOURCE_HINTS. */
#define OMX_RESOURCE_HINTS_COUNT 7u
/** The words of RESOURCE_HINTS in their declared order, as a C initializer list. */
#define OMX_RESOURCE_HINTS_INIT { "footprint-at-rest", "footprint-per-voice", "shared-load", "threads-spawned", "streams-from-disk", "opens-sockets", "activate-time" }
/** Expands `X(code, "word", NAME)` once per word of RESOURCE_HINTS, in order, the code being its place in the order. What a plugin declares about its own footprint, in openmixer's own hints: each a claim plugin-qualify measures and checks, carried by the extension below, as the CLAP draft and as LV2 properties. A hint a plugin does not state is unknown, never zero. */
#define OMX_RESOURCE_HINTS(X) \
    X(0u, "footprint-at-rest", FOOTPRINT_AT_REST) X(1u, "footprint-per-voice", FOOTPRINT_PER_VOICE) X(2u, "shared-load", SHARED_LOAD) X(3u, "threads-spawned", THREADS_SPAWNED) \
    X(4u, "streams-from-disk", STREAMS_FROM_DISK) X(5u, "opens-sockets", OPENS_SOCKETS) X(6u, "activate-time", ACTIVATE_TIME)

#endif /* PLUGIN_HOSTD_PROTOCOL_RESOURCE_HINTS_H */
