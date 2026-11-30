/* Vendored from kaihen-memkeeper (include/memkeeper_protocol.h), protocol version 1. Keep in sync. */
/* memkeeper's IPC protocol and dump format.
 *
 * This header needs only <stdint.h>, so the plugin, clients and host tests
 * share it. memkeeper.h has the client functions for Switch 2 homebrew.
 */
#pragma once

#include <stdint.h>

/// The plugin's name in HEN: the file /kaihen/plugins/memkeeper.nso.
#define MEMKEEPER_PLUGIN_NAME "memkeeper"

/// Protocol and dump format version, in MemkeeperVersionInfo and the dump header.
#define MEMKEEPER_VERSION 1

/// A tag is 1 to MEMKEEPER_TAG_SIZE - 1 characters of [a-z0-9_-], NUL-padded.
/// It names the client's folder: sdmc:/switch/memkeeper/<tag>/.
#define MEMKEEPER_TAG_SIZE 32

/// Registered blocks are whole pages, at most MEMKEEPER_MAX_SIZE bytes.
#define MEMKEEPER_PAGE_SIZE 0x1000u
#define MEMKEEPER_MAX_SIZE (16u * 1024u * 1024u)

/// Size of MemkeeperDumpHeader, which starts every dump file.
#define MEMKEEPER_HEADER_SIZE 128u

/// "MEMKEEP1"
#define MEMKEEPER_MAGIC "MEMKEEP1"

/// The SD card folder that holds every client's folder.
#define MEMKEEPER_ROOT "/switch/memkeeper"

/// Commands on a memkeeper session (CMIF request IDs).
typedef enum {
    /// No input. Returns MemkeeperVersionInfo.
    MemkeeperCommand_GetVersion = 0,
    /// Input MemkeeperRegisterIn and one copy handle: a transfer memory the
    /// client created with Perm_Rw. Sending the PID is optional; it is
    /// recorded in the dump header. One block per session.
    MemkeeperCommand_Register = 1,
    /// No input. Writes the block now to <tag>/snapshot.bin, keeping the
    /// registration. For testing the path end to end.
    MemkeeperCommand_Snapshot = 2,
    /// No input. Unmaps and closes the block without writing it. Send it
    /// before a clean exit; the session can register again afterwards.
    MemkeeperCommand_Release = 3,
} MemkeeperCommand;

typedef struct {
    uint32_t version;      ///< MEMKEEPER_VERSION
    uint32_t header_size;  ///< MEMKEEPER_HEADER_SIZE
    uint64_t max_size;     ///< MEMKEEPER_MAX_SIZE
} MemkeeperVersionInfo;

typedef struct {
    uint64_t size;                    ///< The transfer memory's size.
    char tag[MEMKEEPER_TAG_SIZE];     ///< NUL-terminated.
} MemkeeperRegisterIn;

/// Why a dump was written.
typedef enum {
    /// The session closed without a Close request: the client process ended
    /// (crashed, or was terminated) or closed the handle without serviceClose.
    MemkeeperDumpReason_ConnectionLost = 1,
    /// The client sent a Close request (serviceClose) without Release first.
    MemkeeperDumpReason_CloseRequest = 2,
    /// MemkeeperCommand_Snapshot.
    MemkeeperDumpReason_Snapshot = 3,
} MemkeeperDumpReason;

/// The start of every dump file, followed by payload_size bytes: the block
/// exactly as the client left it. Little-endian.
typedef struct {
    char magic[8];               ///< MEMKEEPER_MAGIC, not NUL-terminated
    uint32_t header_size;        ///< MEMKEEPER_HEADER_SIZE
    uint32_t format_version;     ///< MEMKEEPER_VERSION
    uint64_t payload_size;
    uint32_t reason;             ///< MemkeeperDumpReason
    uint32_t plugin_version;     ///< MEMKEEPER_VERSION of the plugin that wrote it
    uint64_t client_pid;         ///< 0 when the client did not send its PID
    uint64_t register_tick;      ///< System tick at Register
    uint64_t dump_tick;          ///< System tick when the dump started
    uint64_t tick_frequency;     ///< System ticks per second
    char tag[MEMKEEPER_TAG_SIZE];
    uint8_t reserved[32];
} MemkeeperDumpHeader;

#ifdef __cplusplus
static_assert(sizeof(MemkeeperDumpHeader) == MEMKEEPER_HEADER_SIZE, "dump header layout");
static_assert(sizeof(MemkeeperRegisterIn) == 40, "register input layout");
static_assert(sizeof(MemkeeperVersionInfo) == 16, "version layout");
#else
_Static_assert(sizeof(MemkeeperDumpHeader) == MEMKEEPER_HEADER_SIZE, "dump header layout");
_Static_assert(sizeof(MemkeeperRegisterIn) == 40, "register input layout");
_Static_assert(sizeof(MemkeeperVersionInfo) == 16, "version layout");
#endif
