#pragma once
// The "usbl" service of USB Loader NX, with the orders Prisma added to its
// module (tools/usbloader/prisma-modulo.patch, branch usbloader-xenosphere):
// write a game to the drive, check what the drive has, eject it. Any other
// module, or none, says no to open().
#include <switch.h>

#include <cstddef>
#include <string>

namespace switchu::daemon::usb_module {

struct Drive {
    s32 drive;
    u8 state; // 0 unreadable, 1 no games folder, 2 ready, 3 being read
    u8 exfat;
    u8 counting;
    u8 partitions;
    u64 capacity;
    u64 free;
    u32 games, updates, dlc;
    u32 serial;
    char name[0x30];
};
static_assert(sizeof(Drive) == 0x58);

// Why the module said no (its result module is 505).
inline constexpr Result kNotFound = MAKERESULT(505, 16);
inline constexpr Result kInUse = MAKERESULT(505, 24);
inline constexpr Result kNoSpace = MAKERESULT(505, 25);
inline constexpr Result kTooLarge = MAKERESULT(505, 26);
inline constexpr Result kExists = MAKERESULT(505, 27);

class Client {
public:
    ~Client() { close(); }

    bool open() {
        if (m_open || m_other)
            return m_open;
        // Asking sm for a service that is not there waits for it forever.
        const SmServiceName name = smEncodeName("usbl");
        u8 there = 0;
        if (R_FAILED(tipcDispatchInOut(smGetServiceSessionTipc(), 65100, name, there)) || !there)
            return false;
        if (R_FAILED(smGetService(&m_srv, "usbl")))
            return false;
        u32 version = 0;
        if (R_FAILED(serviceDispatchOut(&m_srv, 100, version)) || version < 1) {
            serviceClose(&m_srv);
            m_other = true; // until the next boot
            return false;
        }
        m_version = version;
        m_open = true;
        return true;
    }
    void close() {
        if (m_open)
            serviceClose(&m_srv);
        m_open = false;
    }

    /// Formatting and files other than games came with the second version.
    u32 version() const { return m_open ? m_version : 0; }
    bool takesFiles() const { return version() >= 2; }

    /// Whether the module draws its mark inside the icons, and reading its
    /// config.ini again after changing it there. Its own order for changing it
    /// takes the games off HOME until its Manager closes: not used.
    Result iconMark(bool& on) {
        struct { u8 enabled, isDefault, reserved[6]; } value{};
        const u8 key = 2;
        const Result rc = serviceDispatchInOut(&m_srv, 10, key, value);
        on = value.enabled != 0;
        return rc;
    }
    Result reloadConfig() { return serviceDispatch(&m_srv, 9); }

    s32 listDrives(Drive* out, s32 max) {
        s32 count = 0;
        const Result rc = serviceDispatchOut(&m_srv, 12, count,
            .buffer_attrs = {SfBufferAttr_HipcMapAlias | SfBufferAttr_Out},
            .buffers = {{out, sizeof(Drive) * static_cast<std::size_t>(max)}});
        if (R_FAILED(rc))
            close();
        return R_SUCCEEDED(rc) ? count : 0;
    }
    Result eject(s32 drive) { return serviceDispatchIn(&m_srv, 101, drive); }
    /// `fatTime`: the date the file gets, as FAT keeps it (0 for none).
    Result begin(s32 drive, s64 size, u32 fatTime) {
        const struct { s64 size; s32 drive; u32 time; } in = {size, drive, fatTime};
        return serviceDispatchIn(&m_srv, 102, in);
    }
    Result write(s64 offset, const void* data, std::size_t size) {
        return serviceDispatchIn(&m_srv, 103, offset,
            .buffer_attrs = {SfBufferAttr_HipcMapAlias | SfBufferAttr_In},
            .buffers = {{data, size}});
    }
    Result finish(const char* name, std::size_t length) {
        return serviceDispatch(&m_srv, 104,
            .buffer_attrs = {SfBufferAttr_HipcMapAlias | SfBufferAttr_In},
            .buffers = {{name, length}});
    }
    Result cancel() { return serviceDispatch(&m_srv, 105); }
    Result discard() { return serviceDispatch(&m_srv, 106); }
    /// The drive that has every one of these contents, or -1.
    Result check(const NcmContentId* ids, std::size_t count, s32& drive) {
        return serviceDispatchOut(&m_srv, 107, drive,
            .buffer_attrs = {SfBufferAttr_HipcMapAlias | SfBufferAttr_In},
            .buffers = {{ids, count * sizeof(NcmContentId)}});
    }
    Result read(const NcmContentId& id, s64 offset, void* out, std::size_t size) {
        const struct { NcmContentId id; s64 offset; } in = {id, offset};
        return serviceDispatchIn(&m_srv, 108, in,
            .buffer_attrs = {SfBufferAttr_HipcMapAlias | SfBufferAttr_Out},
            .buffers = {{out, size}});
    }
    /// After check(): the game is played from wherever it now is.
    Result finishCheck(u64 appId, bool readAgain) {
        const struct { u64 id; u8 again; u8 pad[7]; } in = {appId, static_cast<u8>(readAgain), {}};
        return serviceDispatchIn(&m_srv, 109, in);
    }

    /// Erases the drive listDrives() gave with that capacity and serial.
    Result format(s32 drive, u64 capacity, u32 serial, u32 fatTime) {
        const struct { u64 capacity; s32 drive; u32 serial, time, pad; } in = {capacity, drive, serial, fatTime, 0};
        return serviceDispatchIn(&m_srv, 110, in);
    }
    // Files in the drive's "Prisma HOME"; names are paths inside it. Between
    // the first two, write(); cancel() and discard() work for them too.
    Result beginFile(s32 drive, s64 size, u32 fatTime) {
        const struct { s64 size; s32 drive; u32 time; } in = {size, drive, fatTime};
        return serviceDispatchIn(&m_srv, 111, in);
    }
    Result finishFile(const std::string& name) {
        return serviceDispatch(&m_srv, 112,
            .buffer_attrs = {SfBufferAttr_HipcMapAlias | SfBufferAttr_In},
            .buffers = {{name.data(), name.size()}});
    }
    Result openFile(s32 drive, const std::string& name, s64& size) {
        return serviceDispatchInOut(&m_srv, 113, drive, size,
            .buffer_attrs = {SfBufferAttr_HipcMapAlias | SfBufferAttr_In},
            .buffers = {{name.data(), name.size()}});
    }
    Result readFile(s64 offset, void* out, std::size_t size) {
        return serviceDispatchIn(&m_srv, 114, offset,
            .buffer_attrs = {SfBufferAttr_HipcMapAlias | SfBufferAttr_Out},
            .buffers = {{out, size}});
    }
    Result closeFile() { return serviceDispatch(&m_srv, 115); }
    Result makeFolder(s32 drive, const std::string& name) {
        return serviceDispatchIn(&m_srv, 116, drive,
            .buffer_attrs = {SfBufferAttr_HipcMapAlias | SfBufferAttr_In},
            .buffers = {{name.data(), name.size()}});
    }

private:
    Service m_srv{};
    u32 m_version = 0;
    bool m_open = false;
    bool m_other = false; // the author's module, without these orders
};

} // namespace switchu::daemon::usb_module
