// Adapted from nx2-relink/runtime/fault_entry.s.
// Copyright (c) 2026 Olmectron.
//
// Permission is hereby granted, free of charge, to any person obtaining a copy
// of this software and associated documentation files (the "Software"), to deal
// in the Software without restriction, including without limitation the rights
// to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
// copies of the Software, and to permit persons to whom the Software is
// furnished to do so, subject to the following conditions:
//
// The above copyright notice and this permission notice shall be included in all
// copies or substantial portions of the Software.
//
// THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
// IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
// FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
// AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
// LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
// OUT OF OR IN CONNECTION WITH THE USE OR OTHER DEALINGS IN THE SOFTWARE.

    .section .text.switch2_fault_entry, "ax", %progbits
    .balign 4
    .global __wrap___libnx_exception_entry
    .type __wrap___libnx_exception_entry, %function
__wrap___libnx_exception_entry:
    // The report room below, libnx's exception dump and its exception stack are single
    // global buffers. The first faulting thread takes them; the process ends with that
    // report, so a later faulting thread parks here instead of overwriting them.
    adrp x9, switch2_fault_lock
    add x9, x9, :lo12:switch2_fault_lock
1:
    ldaxr w10, [x9]
    cbnz w10, 2f
    mov w10, #1
    stxr w11, w10, [x9]
    cbnz w11, 1b
    b 3f
2:
    clrex
4:
    movz x0, #0x4240
    movk x0, #0xf, lsl #16
    bl svcSleepThread
    b 4b
3:
    adrp x9, switch2_fault_room
    add x9, x9, :lo12:switch2_fault_room
    add x9, x9, #0x8000
    mov x10, sp
    mov sp, x9
    stp x0, x1, [sp, #-48]!
    stp x10, x30, [sp, #16]
    stp x29, x18, [sp, #32]
    mov x2, x29
    bl switch2_fault_raw
    ldp x29, x18, [sp, #32]
    ldp x10, x30, [sp, #16]
    ldp x0, x1, [sp], #48
    mov sp, x10
    b __real___libnx_exception_entry

    .section .bss.switch2_fault_lock, "aw", %nobits
    .balign 4
switch2_fault_lock:
    .space 4

    .section .bss.switch2_fault_room, "aw", %nobits
    .balign 16
switch2_fault_room:
    .space 0x8000
