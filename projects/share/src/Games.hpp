#pragma once
// A game installed on this console, with its update and DLC (Transfer.hpp):
// read from the console's own storage (ncm) and, on the other side, installed
// as the console does, with no file in between.
//
// Not sent: what was bought in the eShop. Its ticket is of one account and one
// console, so the copy would not open there; it is downloaded again instead.
// Saved games are never touched.
#include "Files.hpp"

#include <switch.h>

namespace share {

struct Storages {
    static constexpr NcmStorageId kIds[2] = {NcmStorageId_SdCard, NcmStorageId_BuiltInUser};
    NcmContentMetaDatabase db[2]{};
    NcmContentStorage cs[2]{};
    bool ok[2] = {};
    bool ncm = false;
    bool open();
    ~Storages();
    /// Where a content is, -1 nowhere.
    static int index(int storage) { return storage == NcmStorageId_SdCard ? 0 : 1; }
};

class GameSource : public Source {
public:
    /// What the console has of the game; why, when none of it can go.
    Reason look(std::uint64_t title, Parts& parts);
    /// Only the parts of `mask` (Part).
    Reason build(unsigned mask, Manifest& m);
    Reason read(std::uint32_t stream, std::uint64_t off, std::uint8_t* buf, std::size_t n) override;
    Result rc = 0; // of the call that failed, for the log

private:
    struct Piece {
        MetaItem item;
        std::vector<Stream> streams;
        std::vector<NcmContentId> ids;
        std::vector<TicketItem> tickets;
        int where = 0;
        unsigned part = 0;
        std::uint32_t system = 0;
    };
    std::uint64_t m_title = 0;
    std::vector<Piece> m_pieces;
    unsigned m_lacking = 0;              // the parts of which something cannot go
    Storages m_st;
    std::vector<int> m_where;            // of each stream
    std::vector<NcmContentId> m_ids;
};

class GameSink : public Sink {
public:
    explicit GameSink(Journal& journal) : m_journal(journal) {}
    ~GameSink() override { abandon(); }
    /// What this console lacks, for each storage; or why it is not taken.
    Reason look(const Manifest& m, std::uint64_t missing[2], std::uint64_t free[2]);
    void begin(int storage) { m_to = Storages::index(storage); }
    Reason open(std::uint32_t stream, bool& skip) override;
    Reason write(std::uint32_t stream, std::uint64_t off, const std::uint8_t* buf, std::size_t n) override;
    Reason close(std::uint32_t stream) override;
    /// Everything arrived: recorded as installed. The game must not be open.
    Reason finish();
    void abandon();
    Result rc = 0;

private:
    struct Staged { NcmContentId content; NcmPlaceHolderId placeholder; };
    bool here(int storage, const NcmContentId& id);
    Reason record();
    void removeOlder();
    Storages m_st;
    Journal& m_journal;
    Manifest m_m;
    std::vector<bool> m_use;   // the metas that are new here
    std::vector<bool> m_need;  // their streams
    std::vector<Staged> m_staged;
    std::vector<NcmContentId> m_registered; // not recorded yet
    std::vector<NcmContentId> m_served;     // a USB drive has them (USB Loader NX)
    bool m_base = false;                    // the game itself comes too
    int m_to = 0;
};

/// What a manifest brings, for the owner who receives it.
Parts partsOf(const Manifest& m);

/// Deletes what a cut left half received (a line of the journal).
void dropPlaceholder(int storage, const std::uint8_t* id);

} // namespace share
