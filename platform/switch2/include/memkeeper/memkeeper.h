/* Vendored from kaihen-memkeeper (include/memkeeper.h), protocol version 1. Keep in sync. */
/* Client functions for memkeeper, for Switch 2 homebrew that hbloader starts.
 *
 *     TransferMemory block;
 *     Service keeper;
 *     tmemCreate(&block, 0x40000, Perm_Rw);      // page multiple, <= 16 MiB
 *     memkeeperOpen(&keeper);
 *     memkeeperRegister(&keeper, &block, "mygame");
 *     // ... write breadcrumbs into block.src_addr while running ...
 *     memkeeperClose(&keeper);                    // clean exit: Release, then close
 *     tmemClose(&block);
 *
 * If the process dies while the block is registered, memkeeper writes it to
 * sdmc:/switch/memkeeper/<tag>/crash-trail.bin.
 *
 * Needs <kaihen.h> (libkaihen, from the devkit) for the HEN session.
 */
#pragma once

#include <string.h>
#include <switch.h>
#include <kaihen.h>

#include "memkeeper_protocol.h"

/// Opens a session with the memkeeper plugin through HEN. Fails with HEN's
/// result when the plugin is not installed or not running.
NX_INLINE Result memkeeperOpen(Service* out) {
    Service ro;
    Service hen;
    Result rc = kaihenGetRoSession(&ro);
    if (R_FAILED(rc))
        return rc;
    rc = kaihenOpenHomebrewSession(&ro, &hen);
    if (R_FAILED(rc))
        return rc;
    HenPluginName name;
    memset(&name, 0, sizeof(name));
    memcpy(name.name, MEMKEEPER_PLUGIN_NAME, sizeof(MEMKEEPER_PLUGIN_NAME));
    rc = henOpenPlugin(&hen, &name, out);
    serviceClose(&hen);
    return rc;
}

NX_INLINE Result memkeeperGetVersion(Service* s, MemkeeperVersionInfo* out) {
    return serviceDispatchOut(s, MemkeeperCommand_GetVersion, *out);
}

/// Hands memkeeper the block. The block must come from tmemCreate or
/// tmemCreateFromMemory with Perm_Rw; the client keeps writing to it at
/// block->src_addr. Keep it alive until memkeeperRelease or memkeeperClose.
NX_INLINE Result memkeeperRegister(Service* s, TransferMemory* block, const char* tag) {
    MemkeeperRegisterIn in;
    memset(&in, 0, sizeof(in));
    in.size = block->size;
    const size_t length = strnlen(tag, MEMKEEPER_TAG_SIZE);
    if (length == 0 || length >= MEMKEEPER_TAG_SIZE)
        return MAKERESULT(Module_Libnx, LibnxError_BadInput);
    memcpy(in.tag, tag, length);
    return serviceDispatchIn(s, MemkeeperCommand_Register, in,
        .in_send_pid = true,
        .in_num_handles = 1,
        .in_handles = { block->handle },
    );
}

/// Writes the block now to <tag>/snapshot.bin. For testing.
NX_INLINE Result memkeeperSnapshot(Service* s) {
    return serviceDispatch(s, MemkeeperCommand_Snapshot);
}

/// Unmaps the block in memkeeper without writing it.
NX_INLINE Result memkeeperRelease(Service* s) {
    return serviceDispatch(s, MemkeeperCommand_Release);
}

/// Clean exit: Release, then close the session. The block can be freed
/// (tmemClose) afterwards.
NX_INLINE void memkeeperClose(Service* s) {
    if (!serviceIsActive(s))
        return;
    memkeeperRelease(s);
    serviceClose(s);
}
