// Raw fault reporting adapted from nx2-relink/runtime/fault_raw.c.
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

#include "fault_raw.h"
#include "logging_config.h"

#include <cstring>
#include <cstdio>
#include <sys/stat.h>
#include <ctime>
#include <unistd.h>

extern "C" char _start[];
extern int exception_fd;
void write_fault_status(const char *status);

extern "C" void switch2_fault_raw(u64 kind, const u64 *left, const u64 *frame) {
    static u32 reported;
    if (__atomic_fetch_add(&reported, 1, __ATOMIC_RELAXED) > 2) {
        return;
    }
    write_fault_status("native-exception\n");
    if (exception_fd < 0) {
        return;
    }
    if (!left) {
        char buffer[96];
        const int length = snprintf(buffer, sizeof(buffer), "error=0x%llx missing-context\n", (unsigned long long)kind);
        write(exception_fd, buffer, length);
        return;
    }

    const u64 lr = left[9];
    const u64 sp = left[10];
    const u64 pc = left[11];
    const u32 *tail = reinterpret_cast<const u32 *>(left + 12);
    const u64 far = *reinterpret_cast<const u64 *>(tail + 4);
    lseek(exception_fd, 0, SEEK_SET);
    char buffer[768];
    int length = snprintf(buffer, sizeof(buffer),
            "error=0x%llx pc=0x%llx pc_offset=0x%llx lr=0x%llx lr_offset=0x%llx far=0x%llx esr=0x%x sp=0x%llx\n",
            (unsigned long long)kind,
            (unsigned long long)pc, (unsigned long long)(pc - reinterpret_cast<u64>(_start)),
            (unsigned long long)lr, (unsigned long long)(lr - reinterpret_cast<u64>(_start)),
            (unsigned long long)far, tail[3], (unsigned long long)sp);
    write(exception_fd, buffer, length);
    length = snprintf(buffer, sizeof(buffer),
            "x0=0x%llx x1=0x%llx x2=0x%llx x3=0x%llx x4=0x%llx x5=0x%llx x6=0x%llx x7=0x%llx x8=0x%llx\n",
            (unsigned long long)left[0], (unsigned long long)left[1],
            (unsigned long long)left[2], (unsigned long long)left[3],
            (unsigned long long)left[4], (unsigned long long)left[5],
            (unsigned long long)left[6], (unsigned long long)left[7],
            (unsigned long long)left[8]);
    write(exception_fd, buffer, length);

    for (int i = 0; i < 20 && frame && !(reinterpret_cast<u64>(frame) & 15) &&
            reinterpret_cast<u64>(frame) >= sp && reinterpret_cast<u64>(frame) - sp < 0x400000; i++) {
        length = snprintf(buffer, sizeof(buffer), "frame=%d return=0x%llx return_offset=0x%llx\n", i,
                (unsigned long long)frame[1],
                (unsigned long long)(frame[1] - reinterpret_cast<u64>(_start)));
        write(exception_fd, buffer, length);
        if (frame[0] <= reinterpret_cast<u64>(frame)) {
            break;
        }
        frame = reinterpret_cast<const u64 *>(frame[0]);
    }
}

void switch2_fault_loader() {
    for (u64 at = 0;;) {
        MemoryInfo mi;
        u32 page_info;
        if (R_FAILED(svcQueryMemory(&mi, &page_info, at)) || mi.addr + mi.size <= at) {
            break;
        }
        at = mi.addr + mi.size;
        if (mi.type != MemType_CodeStatic || mi.perm != Perm_Rx || mi.size < 0x1000 || mi.size > 0x100000) {
            continue;
        }
        const u32 *code = reinterpret_cast<const u32 *>(mi.addr);
        if (code[2] != 0x454d4f48) {
            continue;
        }
        for (u64 i = 0; i + 3 < mi.size / 4; i++) {
            if ((code[i] & 0x9F00001F) != 0x90000007 ||
                    (code[i + 1] & 0xFFC003FF) != 0xF94000E7 ||
                    (code[i + 2] & 0xFF00001F) != 0xB4000007 ||
                    code[i + 3] != 0xD61F00E0) {
                continue;
            }
            const u64 page = ((mi.addr + 4 * i) & ~0xFFFull) +
                    ((u64)(((code[i] >> 5) & 0x7FFFF) << 2 | ((code[i] >> 29) & 3)) << 12);
            u64 *variable = reinterpret_cast<u64 *>(page + (u64)((code[i + 1] >> 10) & 0xFFF) * 8);
            MemoryInfo variable_info;
            if (R_FAILED(svcQueryMemory(&variable_info, &page_info, reinterpret_cast<u64>(variable))) ||
                    !(variable_info.perm & Perm_R)) {
                return;
            }
            if (*variable != reinterpret_cast<u64>(_start) && (variable_info.perm & Perm_W)) {
                *variable = reinterpret_cast<u64>(_start);
            }
            return;
        }
        return;
    }
}

int switch2_erpt_last(char *to, size_t size, s64 from, s64 to_time) {
    Service reports, manager;
    int found = -1;
    if (size) {
        to[0] = 0;
    }
    if (R_FAILED(smGetService(&reports, "erpt:r"))) {
        return -1;
    }
    if (R_FAILED(serviceDispatch(&reports, 1, .out_num_objects = 1, .out_objects = &manager))) {
        serviceClose(&reports);
        return -1;
    }

    static u8 list[0x15e8];
    const u32 type = 2;
    if (R_SUCCEEDED(serviceDispatchIn(&manager, 0, type,
                .buffer_attrs = { SfBufferAttr_HipcMapAlias | SfBufferAttr_Out },
                .buffers = { { list, sizeof(list) } }))) {
        const u32 count = *reinterpret_cast<const u32 *>(list);
        found = 0;
        for (u32 i = 0; i < count && i < 12 && !to[0]; i++) {
            s64 when = 0;
            memcpy(&when, list + 8 + i * 0x70 + 0x40, 8);
            if (from && when < from - 5) {
                break;
            }
            if (to_time && when > to_time + 90) {
                continue;
            }
            Service report;
            if (R_FAILED(serviceDispatch(&reports, 0, .out_num_objects = 1, .out_objects = &report))) {
                break;
            }
            struct {
                u8 id[20];
            } input;
            memcpy(input.id, list + 8 + i * 0x70 + 4, 20);
            static u8 header[0x400];
            u32 received = 0;
            if (R_SUCCEEDED(serviceDispatchIn(&report, 0, input)) &&
                    R_SUCCEEDED(serviceDispatchOut(&report, 1, received,
                            .buffer_attrs = { SfBufferAttr_HipcMapAlias | SfBufferAttr_Out },
                            .buffers = { { header, sizeof(header) } }))) {
                for (u32 at = 0; at + 24 < received; at++) {
                    if (memcmp(header + at, "ErrorCode", 9) || (header[at + 9] & 0xE0) != 0xA0) {
                        continue;
                    }
                    const u32 length = header[at + 9] & 31;
                    char code[32] = {};
                    memcpy(code, header + at + 10, length < 31 ? length : 31);
                    if (strncmp(code, "2168-", 5)) {
                        break;
                    }
                    const char *what = !strcmp(code, "2168-0000") ? "illegal instruction" :
                            !strcmp(code, "2168-0001") ? "instruction abort" :
                            !strcmp(code, "2168-0002") ? "data abort" :
                            !strcmp(code, "2168-0003") ? "misaligned access" :
                            !strcmp(code, "2168-0006") ? "break" :
                            !strcmp(code, "2168-0008") ? "unauthorized system call" : "fault";
                    snprintf(to, size, "error %s: %s", code, what);
                    found = 1;
                    break;
                }
            }
            serviceDispatch(&report, 4);
            serviceClose(&report);
        }
    }
    serviceClose(&manager);
    serviceClose(&reports);
    return found;
}

static void write_crash_file(const char *why, const char *detail) {
    FILE *out = fopen("sdmc:/switch/sts2/crash.log", "w");
    if (!out) {
        return;
    }
    const time_t now = time(nullptr);
        char when[32] = {};
    strftime(when, sizeof(when), "%Y-%m-%d %H:%M:%S", gmtime(&now));
    fprintf(out, "STS2 Switch 2 crash report\n");
    fprintf(out, "written: %s (UTC)\n", when);
    fprintf(out, "ended: %s\n", why);
    if (detail && *detail) {
        fprintf(out, "console's record: %s\n", detail);
    }
    fprintf(out, "\nPrevious exception.log:\n--------------------------------------------------------------------------------\n");
    FILE *exception = fopen("sdmc:/switch/sts2/exception.log", "rb");
    if (exception) {
        static char block[0x1000];
        size_t count;
        while ((count = fread(block, 1, sizeof(block), exception)) > 0) {
            fwrite(block, 1, count, out);
        }
        fclose(exception);
    }
    fprintf(out, "\nPrevious godot-cleanup.log:\n--------------------------------------------------------------------------------\n");
    FILE *console = fopen("sdmc:/switch/sts2/godot-cleanup.log", "rb");
    if (console) {
        static char block[0x4000];
        size_t count;
        while ((count = fread(block, 1, sizeof(block), console)) > 0) {
            fwrite(block, 1, count, out);
        }
        fclose(console);
    }
    fprintf(out, "\nPrevious native-game.log:\n--------------------------------------------------------------------------------\n");
    FILE *native = fopen("sdmc:/switch/sts2/native-game.log", "rb");
    if (native) {
        static char block[0x4000];
        size_t count;
        while ((count = fread(block, 1, sizeof(block), native)) > 0) {
            fwrite(block, 1, count, out);
        }
        fclose(native);
    }
    fclose(out);
}

void switch2_check_previous_crash() {
    FILE *left = fopen("sdmc:/switch/sts2/running", "rb");
    if (!left) {
        return;
    }
    long long began = 0;
    if (fscanf(left, "%lld", &began) != 1) {
        began = 0;
    }
    fclose(left);

    char record[160] = {};
    struct stat status;
    const s64 ended = began && !stat("sdmc:/switch/sts2/godot-cleanup.log", &status) && status.st_mtime > began ?
            (s64)status.st_mtime : 0;
    const int fault = began ? switch2_erpt_last(record, sizeof(record), began, ended) : -1;
    if (fault > 0) {
        write_crash_file("the console closed the program for a fault", record);
    } else if (fault < 0) {
        write_crash_file("the previous run ended without clean-exit, and console error reports could not be queried", nullptr);
    }
}

void switch2_mark_running() {
    FILE *marker = fopen("sdmc:/switch/sts2/running", "wb");
    if (marker) {
        fprintf(marker, "%lld\n", (long long)time(nullptr));
        fclose(marker);
    }
}

static void erpt_dump_attachments(Service *reports, Service *manager, u32 report, const u8 *report_id, FILE *index);

void switch2_erpt_dump() {
    if (!switch2_logging_enabled())
        return;
    Service reports;
    if (R_FAILED(smGetService(&reports, "erpt:r"))) {
        return;
    }
    Service manager;
    if (R_FAILED(serviceDispatch(&reports, 1, .out_num_objects = 1, .out_objects = &manager))) {
        serviceClose(&reports);
        return;
    }
    static u8 list[0x15e8];
    const u32 type = 2;
    if (R_FAILED(serviceDispatchIn(&manager, 0, type,
                .buffer_attrs = { SfBufferAttr_HipcMapAlias | SfBufferAttr_Out },
                .buffers = { { list, sizeof(list) } }))) {
        serviceClose(&manager);
        serviceClose(&reports);
        return;
    }

    mkdir("sdmc:/switch/sts2/reports", 0777);
    FILE *list_file = fopen("sdmc:/switch/sts2/reports/list.bin", "wb");
    if (list_file) {
        fwrite(list, 1, sizeof(list), list_file);
        fclose(list_file);
    }
    const u32 count = *reinterpret_cast<const u32 *>(list);
    FILE *index = fopen("sdmc:/switch/sts2/reports/index.txt", "w");
    if (index) {
        fprintf(index, "reports=%u\n", count);
    }
    static u8 buffer[0x10000];
    for (u32 i = 0; i < count && i < 12; i++) {
        const u8 *info = list + 8 + i * 0x70;
        Service report;
        if (R_FAILED(serviceDispatch(&reports, 0, .out_num_objects = 1, .out_objects = &report))) {
            break;
        }
        struct {
            u8 id[20];
        } input;
        memcpy(input.id, info + 4, 20);
        Result rc = serviceDispatchIn(&report, 0, input);
        s64 length = 0;
        if (R_SUCCEEDED(rc))
            serviceDispatchOut(&report, 5, length);
        if (index) {
            fprintf(index, "report %02u type=%u size=%lld open=0x%x\n", i, *reinterpret_cast<const u32 *>(info),
                    (long long)length, rc);
        }
        if (R_SUCCEEDED(rc)) {
            char path[96];
            snprintf(path, sizeof(path), "sdmc:/switch/sts2/reports/%02u.bin", i);
            FILE *out = fopen(path, "wb");
            for (s64 done = 0; out && done < 0x100000;) {
                u32 received = 0;
                const Result read_rc = serviceDispatchOut(&report, 1, received,
                        .buffer_attrs = { SfBufferAttr_HipcMapAlias | SfBufferAttr_Out },
                        .buffers = { { buffer, sizeof(buffer) } });
                if (R_FAILED(read_rc) || !received) {
                    break;
                }
                fwrite(buffer, 1, received, out);
                done += received;
            }
            if (out) {
                fclose(out);
            }
            serviceDispatch(&report, 4);
        }
        serviceClose(&report);
        erpt_dump_attachments(&reports, &manager, i, info + 4, index);
    }
    if (index) {
        fclose(index);
    }
    serviceClose(&manager);
    serviceClose(&reports);
}

// Debugging aid: the console's crash dump (nxdmp) and syslog are error-report attachments,
// not report fields. Dumps each attachment so a host tool (tools/erpt_decode.py) can tell
// whether any of it is readable. IManager 5 GetAttachmentList and ISession 2 OpenAttachment
// are the erpt:r commands from 5.0.0; the raw list is kept in case the layout differs.
static void erpt_dump_attachments(Service *reports, Service *manager, u32 report, const u8 *report_id, FILE *index) {
    static u8 list[0x1000];
    memset(list, 0, sizeof(list));
    struct {
        u8 id[16];
    } input;
    memcpy(input.id, report_id, 16);
    const Result list_rc = serviceDispatchIn(manager, 5, input,
            .buffer_attrs = { SfBufferAttr_HipcMapAlias | SfBufferAttr_Out },
            .buffers = { { list, sizeof(list) } });
    if (index) {
        fprintf(index, "  attachment-list=0x%x\n", list_rc);
    }
    if (R_FAILED(list_rc)) {
        return;
    }
    char path[96];
    snprintf(path, sizeof(path), "sdmc:/switch/sts2/reports/%02u-attachments.bin", report);
    FILE *raw = fopen(path, "wb");
    if (raw) {
        fwrite(list, 1, sizeof(list), raw);
        fclose(raw);
    }

    // AttachmentList: u32 count, then AttachmentInfo[] of 0x48 bytes each: owner ReportId,
    // AttachmentId, u32 flags, u32 size, char name[0x20].
    const u32 count = *reinterpret_cast<const u32 *>(list);
    static u8 buffer[0x10000];
    for (u32 a = 0; a < count && a < 16 && 4 + (a + 1) * 0x48 <= sizeof(list); a++) {
        const u8 *entry = list + 4 + a * 0x48;
        u32 flags, size;
        memcpy(&flags, entry + 32, 4);
        memcpy(&size, entry + 36, 4);
        char name[33] = {};
        memcpy(name, entry + 40, 32);
        for (char &c : name) {
            if (c && (c < 0x20 || c > 0x7e || c == '/')) {
                c = '_';
            }
        }
        Service attachment;
        Result rc = serviceDispatch(reports, 2, .out_num_objects = 1, .out_objects = &attachment);
        if (R_FAILED(rc)) {
            if (index) {
                fprintf(index, "  attachment %u name=%s size=%u flags=0x%x open-session=0x%x\n", a, name, size, flags, rc);
            }
            break;
        }
        memcpy(input.id, entry + 16, 16);
        rc = serviceDispatchIn(&attachment, 0, input);
        s64 length = 0;
        if (R_SUCCEEDED(rc)) {
            serviceDispatchOut(&attachment, 5, length);
        }
        s64 done = 0;
        if (R_SUCCEEDED(rc)) {
            snprintf(path, sizeof(path), "sdmc:/switch/sts2/reports/%02u-%u-%s.bin", report, a, name);
            FILE *out = fopen(path, "wb");
            while (out && done < 0x400000) {
                u32 received = 0;
                const Result read_rc = serviceDispatchOut(&attachment, 1, received,
                        .buffer_attrs = { SfBufferAttr_HipcMapAlias | SfBufferAttr_Out },
                        .buffers = { { buffer, sizeof(buffer) } });
                if (R_FAILED(read_rc) || !received) {
                    break;
                }
                fwrite(buffer, 1, received, out);
                done += received;
            }
            if (out) {
                fclose(out);
            }
            serviceDispatch(&attachment, 4);
        }
        if (index) {
            fprintf(index, "  attachment %u name=%s size=%u flags=0x%x open=0x%x length=%lld read=%lld\n",
                    a, name, size, flags, rc, (long long)length, (long long)done);
        }
        serviceClose(&attachment);
    }
}

// Debugging aid for the fault path: with sdmc:/switch/sts2/faultprobe present, the next launch
// removes the marker and stores to address 0x10 once the engine has started. On retail firmware
// the kernel does not deliver user exceptions, so the expected result is crash.log with
// 2168-0002 on the following launch and an empty exception.log (see PORT_PLAN.md).
void switch2_fault_probe() {
    if (access("sdmc:/switch/sts2/faultprobe", F_OK) != 0) {
        return;
    }
    unlink("sdmc:/switch/sts2/faultprobe");
    write_fault_status("fault-probe\n");
    volatile uintptr_t address = 0x10;
    *reinterpret_cast<volatile u32 *>(address) = 0x53545332;
}
