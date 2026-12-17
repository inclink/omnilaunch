// The USB drive of the tests: an image file, with the faults a drive can have.
#pragma once
#include <stratosphere.hpp>
namespace ams::mitm::usbl::usb {
class MassStorageDevice {
public:
    FILE *f = nullptr; u32 ss = 512; u64 blocks = 0;
    int writes = 0; u64 written_blocks = 0; s64 fail_after = -1;
    Result Read(void *d, u64 lba, u32 n) {
        if (lba + n > blocks) return {8};
        fseeko(f, lba * ss, SEEK_SET);
        return {fread(d, ss, n, f) == n ? 0u : 5u};
    }
    Result Write(const void *s, u64 lba, u32 n) {
        if (lba + n > blocks) return {8};
        if (fail_after >= 0 && fail_after-- == 0) { fail_after = 0; return {5}; }
        ++writes; written_blocks += n;
        fseeko(f, lba * ss, SEEK_SET);
        return {fwrite(s, ss, n, f) == n ? 0u : 5u};
    }
    Result Flush() { fflush(f); return {}; }
    u32 GetBlockSize() const { return ss; }
    u64 GetBlockCount() const { return blocks; }
};
}
