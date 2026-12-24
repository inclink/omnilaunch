#include "Games.hpp"

#include <switchu/usb_loader.hpp>

#include <algorithm>
#include <cstdio>
#include <cstring>

namespace share {

namespace {
static_assert(sizeof(NcmContentMetaKey) == 16 && sizeof(NcmContentId) == 16 && sizeof(NcmPlaceHolderId) == 16 &&
              sizeof(NcmContentInfo) == 24 && sizeof(NcmContentMetaHeader) == 8);

bool same(const NcmContentId& a, const NcmContentId& b) { return std::memcmp(&a, &b, sizeof(a)) == 0; }
NcmContentMetaKey keyOf(const MetaItem& i) {
    NcmContentMetaKey k;
    std::memcpy(&k, i.key, sizeof(k));
    return k;
}
bool sameKey(const NcmContentMetaKey& a, const NcmContentMetaKey& b) {
    return a.id == b.id && a.version == b.version && a.type == b.type;
}

// The contents a USB drive serves (switchu/usb_loader.hpp, without streams):
// ncm says they are on the micro SD card, and they are not.
std::vector<NcmContentId> servedOf(std::uint64_t title) {
    using namespace switchu::usb_loader;
    std::vector<NcmContentId> out;
    std::FILE* f = std::fopen(kKnownContentsPath, "rb");
    if (!f) return out;
    std::uint32_t head[4] = {};
    if (std::fread(head, 1, sizeof(head), f) == sizeof(head) && head[0] == kMagic && head[1] == kVersion) {
        std::uint8_t entry[kEntrySize];
        for (std::uint32_t i = 0; i < std::min(head[2], kMaxEntries) && std::fread(entry, 1, sizeof(entry), f) == sizeof(entry); ++i) {
            std::uint64_t id = 0;
            std::memcpy(&id, entry + kProgramIdOffset, sizeof(id));
            if (applicationOf(id) != title) continue;
            NcmContentId c;
            std::memcpy(&c, entry, sizeof(c));
            out.push_back(c);
        }
    }
    std::fclose(f);
    return out;
}
bool has(const std::vector<NcmContentId>& list, const NcmContentId& id) {
    return std::any_of(list.begin(), list.end(), [&](const NcmContentId& o) { return same(o, id); });
}

Result listKeys(NcmContentMetaDatabase& db, std::uint64_t title, std::vector<NcmContentMetaKey>& keys) {
    keys.resize(512);
    s32 total = 0, written = 0;
    const Result rc = ncmContentMetaDatabaseList(&db, &total, &written, keys.data(), static_cast<s32>(keys.size()),
                                                 NcmContentMetaType_Unknown, title, 0, UINT64_MAX, NcmContentInstallType_Full);
    keys.resize(R_SUCCEEDED(rc) ? static_cast<std::size_t>(written) : 0);
    return R_FAILED(rc) ? rc : total > written ? MAKERESULT(Module_Libnx, LibnxError_ShouldNotHappen) : 0;
}
Result listInfos(NcmContentMetaDatabase& db, const NcmContentMetaKey& key, std::vector<NcmContentInfo>& out) {
    out.clear();
    NcmContentInfo infos[32];
    for (s32 start = 0;; start += 32) {
        s32 n = 0;
        if (Result rc = ncmContentMetaDatabaseListContentInfo(&db, &n, infos, 32, &key, start); R_FAILED(rc)) return rc;
        out.insert(out.end(), infos, infos + n);
        if (n < 32) return 0;
    }
}

// The pieces an update was downloaded with are not kept by the console: its
// record goes without them.
bool dropDeltas(std::vector<std::uint8_t>& blob) {
    NcmContentMetaHeader h;
    if (blob.size() < sizeof(h)) return false;
    std::memcpy(&h, blob.data(), sizeof(h));
    const std::size_t first = sizeof(h) + h.extended_header_size;
    if (blob.size() < first + h.content_count * sizeof(NcmContentInfo)) return false;
    std::vector<std::uint8_t> out(blob.begin(), blob.begin() + static_cast<std::ptrdiff_t>(first));
    u16 kept = 0;
    for (u16 i = 0; i < h.content_count; ++i) {
        const auto at = blob.begin() + static_cast<std::ptrdiff_t>(first + i * sizeof(NcmContentInfo));
        NcmContentInfo info;
        std::memcpy(&info, &*at, sizeof(info));
        if (info.content_type == NcmContentType_DeltaFragment) continue;
        out.insert(out.end(), at, at + sizeof(NcmContentInfo));
        ++kept;
    }
    out.insert(out.end(), blob.begin() + static_cast<std::ptrdiff_t>(first + h.content_count * sizeof(NcmContentInfo)), blob.end());
    h.content_count = kept;
    std::memcpy(out.data(), &h, sizeof(h));
    blob = std::move(out);
    return true;
}

// ── Tickets (es) ────────────────────────────────────────────────────────────
struct Es {
    Service srv{};
    Result rc;
    Es() : rc(smGetService(&srv, "es")) {}
    ~Es() { serviceClose(&srv); }
    Es(const Es&) = delete;
    Es& operator=(const Es&) = delete;

    // The rights whose ticket is of this account and console only.
    Result listPersonal(std::vector<FsRightsId>& out) {
        s32 count = 0, written = 0;
        if (Result r = serviceDispatchOut(&srv, 10, count); R_FAILED(r)) return r;
        out.resize(static_cast<std::size_t>(std::clamp<s32>(count, 0, 20000)));
        if (out.empty()) return 0;
        const Result r = serviceDispatchOut(&srv, 12, written,
            .buffer_attrs = {SfBufferAttr_HipcMapAlias | SfBufferAttr_Out},
            .buffers = {{out.data(), out.size() * sizeof(FsRightsId)}});
        out.resize(R_SUCCEEDED(r) ? static_cast<std::size_t>(std::clamp<s32>(written, 0, count)) : 0);
        return r;
    }
    Result common(const FsRightsId& id, TicketItem& t) {
        struct { u64 ticket, cert; } size{};
        if (Result r = serviceDispatchInOut(&srv, 22, id, size); R_FAILED(r)) return r;
        if (size.ticket == 0 || size.cert == 0 || size.ticket > 0x4000 || size.cert > 0x4000)
            return MAKERESULT(Module_Libnx, LibnxError_BadInput);
        std::memcpy(t.rights, &id, sizeof(t.rights));
        t.ticket.resize(size.ticket);
        t.cert.resize(size.cert);
        return serviceDispatchInOut(&srv, 23, id, size,
            .buffer_attrs = {SfBufferAttr_HipcMapAlias | SfBufferAttr_Out, SfBufferAttr_HipcMapAlias | SfBufferAttr_Out},
            .buffers = {{t.ticket.data(), t.ticket.size()}, {t.cert.data(), t.cert.size()}});
    }
    Result import(const TicketItem& t) {
        return serviceDispatch(&srv, 1,
            .buffer_attrs = {SfBufferAttr_HipcMapAlias | SfBufferAttr_In, SfBufferAttr_HipcMapAlias | SfBufferAttr_In},
            .buffers = {{t.ticket.data(), t.ticket.size()}, {t.cert.data(), t.cert.size()}});
    }
};

// ── The console's list of games (ns), as the daemon's cart_install.cpp ──────
struct ContentStorageRecord {
    NcmContentMetaKey key;
    u8 storageId;
    u8 pad[7];
};
static_assert(sizeof(ContentStorageRecord) == 0x18);

Result listRecord(Service* srv, u64 title, std::vector<ContentStorageRecord>& out) {
    out.clear();
    for (u64 offset = 0;;) {
        ContentStorageRecord buf[16] = {};
        u32 read = 0;
        const struct { u64 offset; u64 id; } in = {offset, title};
        const Result rc = serviceDispatchInOut(srv, 17, in, read,
            .buffer_attrs = {SfBufferAttr_HipcMapAlias | SfBufferAttr_Out},
            .buffers = {{buf, sizeof(buf)}});
        if (R_FAILED(rc)) return rc;
        for (u32 i = 0; i < read && i < 16; ++i) out.push_back(buf[i]);
        if (read < 16) return 0;
        offset += read;
    }
}
// The console knows the game itself, also from its card.
bool recorded(u64 title) {
    if (R_FAILED(nsInitialize())) return false;
    Service am{};
    std::vector<ContentStorageRecord> list;
    bool there = false;
    if (R_SUCCEEDED(nsGetApplicationManagerInterface(&am))) {
        if (R_SUCCEEDED(listRecord(&am, title, list)))
            there = std::any_of(list.begin(), list.end(), [](const ContentStorageRecord& r) {
                return r.key.type == NcmContentMetaType_Application; });
        serviceClose(&am);
    }
    nsExit();
    return there;
}
Result deleteRecord(Service* srv, u64 title) { return serviceDispatchIn(srv, 27, title); }
Result pushRecord(Service* srv, u64 title, const std::vector<ContentStorageRecord>& records) {
    const struct { u8 lastModifiedEvent; u8 pad[7]; u64 id; } in = {3, {}, title};
    return serviceDispatchIn(srv, 16, in,
        .buffer_attrs = {SfBufferAttr_HipcMapAlias | SfBufferAttr_In},
        .buffers = {{records.data(), records.size() * sizeof(ContentStorageRecord)}});
}
} // namespace

// ── Storages ────────────────────────────────────────────────────────────────
bool Storages::open() {
    if (!ncm) ncm = R_SUCCEEDED(ncmInitialize());
    if (!ncm) return false;
    for (int i = 0; i < 2; ++i) {
        if (ok[i] || R_FAILED(ncmOpenContentMetaDatabase(&db[i], kIds[i]))) continue;
        ok[i] = R_SUCCEEDED(ncmOpenContentStorage(&cs[i], kIds[i]));
        if (!ok[i]) ncmContentMetaDatabaseClose(&db[i]);
    }
    return ok[0] || ok[1];
}
Storages::~Storages() {
    for (int i = 0; i < 2; ++i)
        if (ok[i]) {
            ncmContentStorageClose(&cs[i]);
            ncmContentMetaDatabaseClose(&db[i]);
        }
    if (ncm) ncmExit();
}

// ── From here ───────────────────────────────────────────────────────────────
Reason GameSource::look(std::uint64_t title, Parts& parts) {
    m_title = title;
    parts = {};
    m_pieces.clear();
    m_lacking = 0;
    if (!m_st.open()) return "storage";
    struct Found { NcmContentMetaKey key; int where; };
    std::vector<Found> found;
    for (int i = 0; i < 2; ++i) {
        if (!m_st.ok[i]) continue;
        std::vector<NcmContentMetaKey> keys;
        if (rc = listKeys(m_st.db[i], title, keys); R_FAILED(rc)) return "list";
        for (const auto& k : keys) {
            // The newest of each, once.
            const auto old = std::find_if(found.begin(), found.end(),
                                          [&](const Found& f) { return f.key.id == k.id && f.key.type == k.type; });
            if (old == found.end()) found.push_back({k, i});
            else if (k.version > old->key.version) *old = {k, i};
        }
    }
    const auto served = servedOf(title);
    std::vector<FsRightsId> personal;
    Es es;
    const bool knowPersonal = R_SUCCEEDED(es.rc) && R_SUCCEEDED(es.listPersonal(personal));
    bool game = false;
    Reason noBase = nullptr;
    for (const auto& f : found) {
        const bool app = f.key.type == NcmContentMetaType_Application;
        if (!app && f.key.type != NcmContentMetaType_Patch && f.key.type != NcmContentMetaType_AddOnContent &&
            f.key.type != NcmContentMetaType_DataPatch)
            continue;
        MetaItem item;
        std::memcpy(item.key, &f.key, sizeof(item.key));
        u64 size = 0, got = 0;
        rc = ncmContentMetaDatabaseGetSize(&m_st.db[f.where], &size, &f.key);
        if (R_SUCCEEDED(rc) && size > 0 && size <= 256 * 1024) {
            item.blob.resize(size);
            rc = ncmContentMetaDatabaseGet(&m_st.db[f.where], &f.key, &got, item.blob.data(), size);
        }
        if (R_FAILED(rc) || got == 0) return "list";
        item.blob.resize(std::min(got, size));
        std::vector<NcmContentInfo> infos;
        if (rc = listInfos(m_st.db[f.where], f.key, infos); R_FAILED(rc)) return "list";
        std::vector<Stream> streams;
        std::vector<NcmContentId> ids;
        std::vector<TicketItem> tickets;
        Reason why = nullptr;
        for (const auto& info : infos) {
            if (info.content_type == NcmContentType_DeltaFragment) continue;
            Stream s;
            s64 bytes = 0;
            bool there = false;
            rc = ncmContentStorageHas(&m_st.cs[f.where], &there, &info.content_id);
            if (R_SUCCEEDED(rc) && there) rc = ncmContentStorageGetSizeFromContentId(&m_st.cs[f.where], &bytes, &info.content_id);
            if (R_FAILED(rc) || !there || bytes <= 0) { why = "incomplete"; break; }
            if (f.where == 0 && has(served, info.content_id)) { why = "usb"; break; }
            NcmRightsId rights{};
            rc = ncmContentStorageGetRightsIdFromContentId(&m_st.cs[f.where], &rights, &info.content_id,
                                                           static_cast<FsContentAttributes>(info.attr));
            if (R_FAILED(rc)) { why = "ticket"; break; }
            const FsRightsId none{};
            if (std::memcmp(&rights.rights_id, &none, sizeof(none)) != 0) {
                if (!knowPersonal) { why = "ticket"; break; }
                if (std::any_of(personal.begin(), personal.end(), [&](const FsRightsId& p) {
                        return std::memcmp(&p, &rights.rights_id, sizeof(p)) == 0; })) { why = "eshop"; break; }
                const auto known = [&](const std::vector<TicketItem>& list) {
                    return std::any_of(list.begin(), list.end(), [&](const TicketItem& t) {
                        return std::memcmp(t.rights, &rights.rights_id, sizeof(t.rights)) == 0; });
                };
                if (!known(tickets)) {
                    TicketItem t;
                    if (rc = es.common(rights.rights_id, t); R_FAILED(rc)) { why = "ticket"; break; }
                    tickets.push_back(std::move(t));
                }
            }
            s.size = static_cast<std::uint64_t>(bytes);
            std::memcpy(s.id, &info.content_id, sizeof(s.id));
            streams.push_back(s);
            ids.push_back(info.content_id);
        }
        if (!why && !dropDeltas(item.blob)) why = "list";
        const unsigned part = app ? PartBase : f.key.type == NcmContentMetaType_Patch ? PartUpdate : PartDlc;
        const int at = app ? 0 : part == PartUpdate ? 1 : 2;
        game = game || app;
        parts.here |= part;
        if (why) {
            // Bought in the eShop, mostly: the rest can go, and the owner is told.
            if (app && std::strcmp(why, "eshop") != 0) return why;
            if (app) noBase = why;
            m_lacking |= part;
            continue;
        }
        parts.can |= part;
        if (f.key.type == NcmContentMetaType_AddOnContent) ++parts.dlc;
        for (const auto& s : streams) parts.bytes[at] += s.size;
        Piece piece;
        if (app || f.key.type == NcmContentMetaType_Patch) {
            // Both kinds have the firmware they need in the same place.
            u32 needs = 0;
            const std::size_t from = sizeof(NcmContentMetaHeader) + 8;
            if (item.blob.size() >= from + 4) std::memcpy(&needs, item.blob.data() + from, 4);
            piece.system = needs;
        }
        piece.item = std::move(item);
        piece.streams = std::move(streams);
        piece.ids = std::move(ids);
        piece.tickets = std::move(tickets);
        piece.where = f.where;
        piece.part = part;
        m_pieces.push_back(std::move(piece));
    }
    rc = 0;
    return !game ? "nogame" : parts.can == 0 ? noBase : nullptr;
}

Reason GameSource::build(unsigned mask, Manifest& m) {
    m.type = JobType::Game;
    m.title = m_title;
    unsigned can = 0;
    for (auto& p : m_pieces) {
        can |= p.part;
        if (!(p.part & mask)) continue;
        m.system = std::max(m.system, p.system);
        for (std::size_t i = 0; i < p.streams.size(); ++i) {
            std::uint32_t n = 0;
            while (n < m_ids.size() && !same(m_ids[n], p.ids[i])) ++n;
            if (n == m_ids.size()) {
                m.streams.push_back(p.streams[i]);
                m_ids.push_back(p.ids[i]);
                m_where.push_back(p.where);
            }
            p.item.streams.push_back(n);
        }
        for (auto& t : p.tickets)
            if (std::none_of(m.tickets.begin(), m.tickets.end(), [&](const TicketItem& o) {
                    return std::memcmp(o.rights, t.rights, sizeof(t.rights)) == 0; }))
                m.tickets.push_back(std::move(t));
        m.metas.push_back(std::move(p.item));
    }
    m_pieces.clear();
    // Left out though it was wanted: not what the owner took away.
    m.partial = (m_lacking & (mask | ~can)) != 0;
    return m.metas.empty() ? "nogame" : m.streams.size() > 4096 || m.metas.size() > 1024 ? "toomany" : nullptr;
}

Reason GameSource::read(std::uint32_t stream, std::uint64_t off, std::uint8_t* buf, std::size_t n) {
    rc = ncmContentStorageReadContentIdFile(&m_st.cs[m_where[stream]], buf, n, &m_ids[stream], static_cast<s64>(off));
    return R_FAILED(rc) ? "read" : nullptr;
}

// ── Here ────────────────────────────────────────────────────────────────────
bool GameSink::here(int storage, const NcmContentId& id) {
    bool there = false;
    return m_st.ok[storage] && R_SUCCEEDED(ncmContentStorageHas(&m_st.cs[storage], &there, &id)) && there &&
           !(storage == 0 && has(m_served, id));
}

Parts partsOf(const Manifest& m) {
    Parts p;
    for (const auto& i : m.metas) {
        const auto type = keyOf(i).type;
        const int at = type == NcmContentMetaType_Application ? 0 : type == NcmContentMetaType_Patch ? 1 : 2;
        p.here |= 1u << at;
        if (type == NcmContentMetaType_AddOnContent) ++p.dlc;
        for (const auto n : i.streams) p.bytes[at] += m.streams[n].size;
    }
    p.can = p.here;
    return p;
}

Reason GameSink::look(const Manifest& m, std::uint64_t missing[2], std::uint64_t free[2]) {
    m_m = m;
    missing[0] = missing[1] = free[0] = free[1] = 0;
    if (!m_st.open()) return "storage";
    // libnx's version of this console: major << 16 | minor << 8 | micro.
    const u32 v = hosversionGet();
    const u32 mine = (HOSVER_MAJOR(v) << 26) | (HOSVER_MINOR(v) << 20) | (HOSVER_MICRO(v) << 16);
    if ((m.system & 0xFFFF0000u) > mine) return "firmware";
    // Each part must be of this game: nothing else is ever installed.
    bool app = false;
    for (const auto& i : m.metas) {
        const auto k = keyOf(i);
        const bool isApp = k.type == NcmContentMetaType_Application && k.id == m.title;
        const bool patch = k.type == NcmContentMetaType_Patch && k.id == (m.title | 0x800);
        const bool dlc = (k.type == NcmContentMetaType_AddOnContent || k.type == NcmContentMetaType_DataPatch) &&
                         (k.id & ~0x1FFFULL) == (m.title & ~0x1FFFULL);
        NcmContentMetaHeader h{};
        if (i.blob.size() >= sizeof(h)) std::memcpy(&h, i.blob.data(), sizeof(h));
        if ((!isApp && !patch && !dlc) || (m.title >> 56) != 0x01 || (m.title >> 32) == 0x01000000 ||
            h.content_count != i.streams.size() || i.streams.empty() ||
            i.blob.size() < sizeof(h) + h.extended_header_size + h.content_count * sizeof(NcmContentInfo))
            return "invalid";
        app = app || isApp;
    }
    m_base = app;
    m_served = servedOf(m.title);
    m_use.assign(m.metas.size(), true);
    m_need.assign(m.streams.size(), false);
    std::vector<NcmContentMetaKey> mineKeys;
    for (int i = 0; i < 2; ++i) {
        std::vector<NcmContentMetaKey> keys;
        if (m_st.ok[i] && R_SUCCEEDED(listKeys(m_st.db[i], m.title, keys)))
            mineKeys.insert(mineKeys.end(), keys.begin(), keys.end());
    }
    // An update or DLC alone is of use only with the game here.
    if (!app && std::none_of(mineKeys.begin(), mineKeys.end(), [](const NcmContentMetaKey& k) {
            return k.type == NcmContentMetaType_Application; }) && !recorded(m.title))
        return "nobase";
    for (std::size_t i = 0; i < m.metas.size(); ++i) {
        const auto k = keyOf(m.metas[i]);
        for (const auto& o : mineKeys)
            if (o.id == k.id && o.type == k.type && o.version >= k.version) m_use[i] = false;
        if (m_use[i])
            for (const auto n : m.metas[i].streams) m_need[n] = true;
    }
    if (std::none_of(m_use.begin(), m_use.end(), [](bool b) { return b; })) return "have";
    for (int i = 0; i < 2; ++i) {
        s64 room = 0;
        if (m_st.ok[i] && R_SUCCEEDED(ncmContentStorageGetFreeSpaceSize(&m_st.cs[i], &room)) && room > 0)
            free[i] = static_cast<std::uint64_t>(room);
        for (std::size_t n = 0; n < m.streams.size(); ++n) {
            NcmContentId id;
            std::memcpy(&id, m.streams[n].id, sizeof(id));
            if (m_need[n] && !here(i, id)) missing[i] += m.streams[n].size;
        }
    }
    return nullptr;
}

Reason GameSink::open(std::uint32_t stream, bool& skip) {
    Staged item{};
    std::memcpy(&item.content, m_m.streams[stream].id, sizeof(item.content));
    if (!m_need[stream] || here(m_to, item.content)) {
        skip = true;
        return nullptr;
    }
    rc = ncmContentStorageGeneratePlaceHolderId(&m_st.cs[m_to], &item.placeholder);
    if (R_SUCCEEDED(rc)) {
        char line[64];
        int at = std::snprintf(line, sizeof(line), "P %d ", static_cast<int>(Storages::kIds[m_to]));
        const auto* b = reinterpret_cast<const std::uint8_t*>(&item.placeholder);
        for (int i = 0; i < 16; ++i) at += std::snprintf(line + at, sizeof(line) - static_cast<std::size_t>(at), "%02x", b[i]);
        m_journal.note(line);
        rc = ncmContentStorageCreatePlaceHolder(&m_st.cs[m_to], &item.content, &item.placeholder,
                                                static_cast<s64>(m_m.streams[stream].size));
    }
    if (R_FAILED(rc)) return "create";
    m_staged.push_back(item);
    return nullptr;
}

Reason GameSink::write(std::uint32_t, std::uint64_t off, const std::uint8_t* buf, std::size_t n) {
    rc = ncmContentStorageWritePlaceHolder(&m_st.cs[m_to], &m_staged.back().placeholder, off, buf, n);
    return R_FAILED(rc) ? "write" : nullptr;
}

Reason GameSink::close(std::uint32_t) { return nullptr; }

Reason GameSink::finish() {
    if (!m_m.tickets.empty()) {
        Es es;
        rc = es.rc;
        for (const auto& t : m_m.tickets)
            if (R_SUCCEEDED(rc)) rc = es.import(t);
        if (R_FAILED(rc)) return "ticket";
    }
    // A drive's entries for these contents: the module forgets them (nothing
    // is deleted from the drive).
    if (m_st.ok[0])
        for (std::size_t n = 0; n < m_m.streams.size(); ++n) {
            NcmContentId id;
            std::memcpy(&id, m_m.streams[n].id, sizeof(id));
            if (m_need[n] && has(m_served, id)) ncmContentStorageDelete(&m_st.cs[0], &id);
        }
    while (!m_staged.empty()) {
        const Staged item = m_staged.back();
        rc = ncmContentStorageRegister(&m_st.cs[m_to], &item.content, &item.placeholder);
        if (R_FAILED(rc)) return "register";
        m_registered.push_back(item.content);
        m_staged.pop_back();
    }
    for (std::size_t i = 0; i < m_m.metas.size(); ++i) {
        if (!m_use[i]) continue;
        const auto k = keyOf(m_m.metas[i]);
        rc = ncmContentMetaDatabaseSet(&m_st.db[m_to], &k, m_m.metas[i].blob.data(), m_m.metas[i].blob.size());
        if (R_FAILED(rc)) return "metaset";
    }
    if (rc = ncmContentMetaDatabaseCommit(&m_st.db[m_to]); R_FAILED(rc)) return "commit";
    m_registered.clear(); // the console's own from here on
    return record();
}

Reason GameSink::record() {
    if (rc = nsInitialize(); R_FAILED(rc)) return "ns";
    Service am{};
    rc = nsGetApplicationManagerInterface(&am);
    Reason why = R_FAILED(rc) ? "ns" : nullptr;
    std::vector<ContentStorageRecord> old, now;
    if (!why) {
        listRecord(&am, m_m.title, old); // none for a game that is new here
        auto replaced = [&](const NcmContentMetaKey& k) {
            for (std::size_t i = 0; i < m_m.metas.size(); ++i) {
                const auto n = keyOf(m_m.metas[i]);
                if (m_use[i] && n.id == k.id && n.type == k.type && n.version >= k.version) return true;
            }
            return false;
        };
        for (const auto& r : old)
            if (!replaced(r.key) && (!m_base || r.storageId != NcmStorageId_GameCard)) now.push_back(r);
        for (std::size_t i = 0; i < m_m.metas.size(); ++i)
            if (m_use[i]) {
                ContentStorageRecord r{};
                r.key = keyOf(m_m.metas[i]);
                r.storageId = static_cast<u8>(Storages::kIds[m_to]);
                now.push_back(r);
            }
        // An update alone never takes the place of the game's own record.
        if (!m_base && old.empty()) {
            why = "record";
        } else if (deleteRecord(&am, m_m.title); R_FAILED(rc = pushRecord(&am, m_m.title, now))) {
            const Result failed = rc;
            if (!old.empty()) pushRecord(&am, m_m.title, old);
            rc = failed;
            why = "record";
        }
    }
    serviceClose(&am);
    nsExit();
    if (!why) removeOlder();
    return why;
}

// The update this one replaces would only take up room.
void GameSink::removeOlder() {
    for (int i = 0; i < 2; ++i) {
        std::vector<NcmContentMetaKey> keys;
        if (!m_st.ok[i] || R_FAILED(listKeys(m_st.db[i], m_m.title, keys))) continue;
        bool changed = false;
        for (const auto& k : keys) {
            const bool older = std::any_of(m_m.metas.begin(), m_m.metas.end(), [&](const MetaItem& n) {
                const auto o = keyOf(n);
                return m_use[static_cast<std::size_t>(&n - m_m.metas.data())] && o.id == k.id && o.type == k.type &&
                       o.version > k.version;
            });
            std::vector<NcmContentInfo> infos;
            if (!older || R_FAILED(listInfos(m_st.db[i], k, infos))) continue;
            if (R_FAILED(ncmContentMetaDatabaseRemove(&m_st.db[i], &k))) continue;
            changed = true;
            for (const auto& info : infos) {
                const bool used = std::any_of(m_m.streams.begin(), m_m.streams.end(), [&](const Stream& s) {
                    return std::memcmp(s.id, &info.content_id, sizeof(s.id)) == 0;
                });
                if (!used) ncmContentStorageDelete(&m_st.cs[i], &info.content_id);
            }
        }
        if (changed) ncmContentMetaDatabaseCommit(&m_st.db[i]);
    }
}

void GameSink::abandon() {
    for (const auto& item : m_staged) ncmContentStorageDeletePlaceHolder(&m_st.cs[m_to], &item.placeholder);
    for (const auto& id : m_registered) ncmContentStorageDelete(&m_st.cs[m_to], &id);
    m_staged.clear();
    m_registered.clear();
}

void dropPlaceholder(int storage, const std::uint8_t* id) {
    if (storage != NcmStorageId_SdCard && storage != NcmStorageId_BuiltInUser) return;
    Storages st;
    if (!st.open() || !st.ok[Storages::index(storage)]) return;
    NcmPlaceHolderId ph;
    std::memcpy(&ph, id, sizeof(ph));
    ncmContentStorageDeletePlaceHolder(&st.cs[Storages::index(storage)], &ph);
}

} // namespace share
