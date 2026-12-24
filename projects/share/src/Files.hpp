#pragma once
// ROMs and homebrew (Transfer.hpp): plain files of the micro SD card. Only the
// C library here, so tools/share_test.sh runs it on a PC with another root.
#include "Transfer.hpp"

#include <utility>

namespace share {

// Written down while something is half received, to clean up after a cut
// (main.cpp): "F <path>" or "P <storage> <placeholder>".
class Journal {
public:
    virtual ~Journal() = default;
    virtual void note(const std::string& line) = 0;
};

/// The last file that could not be read or written, for the log and the menu:
/// a short word alone does not say which one nor why.
struct Fault {
    std::string path;
    const char* step = "";    // "size" "open" "read" "seek" "write" "name"
    int err = 0;              // errno
    unsigned rc = 0;          // the console's own
};
extern Fault fault;

class FileSource : public Source {
public:
    explicit FileSource(std::string root) : m_root(std::move(root)) {}
    ~FileSource() override { close(); }
    /// `paths`: from the root. `buf` is kMaxBlock bytes.
    Reason build(const std::vector<std::string>& paths, std::uint8_t* buf, Manifest& m);
    /// The menu's pictures (Manifest::pictures), after everything else: the
    /// path there and the file here. One that cannot be read is left out.
    void addPictures(const std::vector<std::pair<std::string, std::string>>& list, std::uint8_t* buf, Manifest& m);
    Reason read(std::uint32_t stream, std::uint64_t off, std::uint8_t* buf, std::size_t n) override;

private:
    void close();
    Reason readFile(std::uint32_t stream, std::uint64_t off, std::uint8_t* buf, std::size_t n);
    std::uint32_t m_first = 0;           // the first stream that is a file
    std::uint32_t m_picture = UINT32_MAX; // and the first picture
    std::string m_root;
    std::vector<std::string> m_paths;
    std::FILE* m_file = nullptr;
    std::uint32_t m_open = 0;
    std::uint64_t m_at = 0;
};

class FileSink : public Sink {
public:
    FileSink(std::string root, Journal& journal) : m_root(std::move(root)), m_journal(journal) {}
    ~FileSink() override { abandon(); }
    /// What is already here: how many bytes are missing and how many files
    /// with that name are different (they would be replaced).
    void look(const Manifest& m, std::uint8_t* buf, std::uint64_t& missing, unsigned& replaces);
    Reason open(std::uint32_t stream, bool& skip) override;
    Reason write(std::uint32_t stream, std::uint64_t off, const std::uint8_t* buf, std::size_t n) override;
    Reason close(std::uint32_t stream) override;
    /// Everything arrived: each one takes its name.
    Reason finish();
    /// Deletes what is half received.
    void abandon();

private:
    std::string part(std::uint32_t stream) const { return m_root + m_streams[stream].path + ".prisma"; }
    std::string m_root;
    Journal& m_journal;
    std::vector<Stream> m_streams;
    std::vector<bool> m_here;           // the same file is already here
    std::vector<std::uint32_t> m_parts; // written apart, not named yet
    std::uint32_t m_picture = 0;        // the first one: from there on nothing fails
    std::FILE* m_file = nullptr;
};

} // namespace share
