#pragma once
// Which button does what on a controller (Prisma HOME 2.2), kept by the
// console itself: it applies in every game, as from the console's settings.
//
// The console takes, for each button of the controller, 40 bytes that say what
// it does. What is in them is not documented, so they are never made up: the
// ones of the controller as it comes from the factory are read, and a button
// that has to do what another does gets that one's. If what is read does not
// look like that, nothing is written (`usable`).
#include <array>
#include <cstdint>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace padremap {

// The numbers of HidcfgDigitalButtonAssignment.
enum Fn : int { A, B, X, Y, StickL, StickR, L, R, ZL, ZR, Minus, Plus, Left, Up, Right, Down, LeftSL, LeftSR, RightSL, RightSR, Home, Capture, None };

enum class Kind { Full, Left, Right };

struct Unit { // one thing with its own radio: a Pro Controller, or each Joy-Con
    Kind kind = Kind::Full;
    std::array<std::uint8_t, 6> address{};
};

/// Its buttons, in the order the console keeps them.
const std::vector<int>& buttonsOf(Kind kind);
/// How many bytes the console keeps for one.
std::size_t bytesOf(Kind kind);

/// The console, or a pretended one in the tests.
class Console {
public:
    virtual ~Console() = default;
    virtual bool supported(const Unit& unit) = 0;
    virtual bool enabled(const Unit& unit, bool& on) = 0;
    virtual bool read(const Unit& unit, std::vector<std::uint8_t>& bytes) = 0;
    virtual bool write(const Unit& unit, const std::vector<std::uint8_t>& bytes) = 0; ///< and turns it on
    virtual bool remove(const Unit& unit) = 0;                                       ///< as it came
    /// The factory bytes of that kind, kept since they were read once.
    virtual bool known(Kind, std::vector<std::uint8_t>&) { return false; }
    virtual void remember(Kind, const std::vector<std::uint8_t>&) {}
    virtual void wait() {} ///< a moment, for what was asked to show
};

/// The real one; nullptr if the console does not offer it.
std::unique_ptr<Console> openConsole();

/// One controller in use: a Pro Controller, or one or two Joy-Con.
class Session {
public:
    /// Reads it. False: it cannot be changed from here.
    bool load(Console& console, std::vector<Unit> units);
    bool usable() const { return m_usable; }
    /// Not usable, but it can go back to how it came (`restore`).
    bool restorable() const { return !m_usable && !m_units.empty(); }
    /// Takes off whatever its buttons were changed to and reads it again.
    bool restore();
    /// What each of its buttons does now (button -> function).
    const std::map<int, int>& current() const { return m_current; }
    /// Everything a button of it could do.
    std::vector<int> functions() const;
    std::map<int, int> factory() const;
    /// Writes and reads back. On failure it leaves it as it was.
    bool apply(const std::map<int, int>& map);
    /// As it was before the last apply.
    bool undo();

private:
    using Block = std::array<std::uint8_t, 40>;
    struct Part {
        Unit unit;
        std::vector<std::uint8_t> base, now;
        bool custom = false;
    };
    bool put(Part& part, const std::vector<std::uint8_t>& bytes, bool custom);
    bool factoryOf(Part& part);
    std::map<int, int> read(const Part& part) const;
    void refresh();
    Console* m_console = nullptr;
    std::vector<Unit> m_units; // all of them can be changed, says the console
    std::vector<Part> m_parts;
    std::vector<std::pair<std::vector<std::uint8_t>, bool>> m_before;
    std::map<int, Block> m_does; // function -> its bytes
    std::map<int, int> m_current;
    bool m_usable = false;
};

/// The controllers in use now that have buttons to change.
struct Pad { int player = 0; std::vector<Unit> units; }; // player 0: on the console
std::vector<Pad> padsInUse();

} // namespace padremap
