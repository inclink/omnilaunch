// CardsHomeActivity, what the icons left in the row under the cards are (4.9): their
// pictures, opening one, its small menu, and the line in the + menu that puts a
// card there. How they are moved: CardsDock.cpp.

#include "cards/CardsHomeActivity.hpp"
#include "cards/CardsHomeShared.hpp"
#include "cards/CardsPages.hpp"
#include "core/IconPack.hpp"
#include "home/HomeCore.hpp"
#include "widgets/OverlayDialog.hpp"
#include <nxui/Application.hpp>
#include <nxui/core/I18n.hpp>
#include <nxui/core/ThreadPool.hpp>
#include <algorithm>
#include <chrono>

namespace cards {

namespace {
using Item = AppConfig::CardsPrefs::DockItem;

// Half its size, each point the mean of four: textures have no smaller copies of
// themselves, and at 60 px a picture of 256 sparkles.
void halve(IconStreamer::DecodedIcon& icon) {
    const int w = icon.w / 2, h = icon.h / 2;
    if (w < 1 || h < 1 || icon.rgba.size() < static_cast<std::size_t>(icon.w) * static_cast<std::size_t>(icon.h) * 4)
        return;
    const auto row = static_cast<std::size_t>(icon.w) * 4;
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x)
            for (int c = 0; c < 4; ++c) {
                const std::size_t at = static_cast<std::size_t>(y) * 2 * row + static_cast<std::size_t>(x) * 8 + static_cast<std::size_t>(c);
                const int sum = icon.rgba[at] + icon.rgba[at + 4] + icon.rgba[at + row] + icon.rgba[at + row + 4];
                icon.rgba[(static_cast<std::size_t>(y) * static_cast<std::size_t>(w) + static_cast<std::size_t>(x)) * 4 + static_cast<std::size_t>(c)] =
                    static_cast<std::uint8_t>((sum + 2) / 4);
            }
    icon.w = w;
    icon.h = h;
    icon.rgba.resize(static_cast<std::size_t>(w) * static_cast<std::size_t>(h) * 4);
}
} // namespace

const nxui::Texture* CardsHomeActivity::dockIcon(const Item& item) {
    const std::uint64_t id = item.id;
    // Until its own small one is ready, that of its card.
    const auto meanwhile = [&]() -> const nxui::Texture* {
        const int at = m_catalog.indexOf(id);
        return at >= 0 && m_catalog.at(at).icon && m_catalog.at(at).icon->valid() ? m_catalog.at(at).icon.get() : m_catalog.parkedIcon(id);
    };
    if (const auto it = m_pinIcons.find(id); it != m_pinIcons.end())
        return it->second && it->second->valid() ? it->second.get() : meanwhile();
    auto job = m_pinJobs.find(id);
    if (job == m_pinJobs.end()) {
        if (!m_core.threadPool().acceptingTasks())
            return meanwhile();
        std::string file, hb;
        if (item.icon.rfind("file:", 0) == 0 || item.icon.rfind("tile:", 0) == 0)
            file = item.icon.substr(5);
        else if (item.icon.rfind("hb:", 0) == 0)
            hb = item.icon.substr(3);
        if (const char* rel = pages::isSystemId(id) ? systemTileIcon(id) : nullptr) // whatever pack is in use now
            file = iconpack::resolve(rel, std::string(kAssets) + "/icons/" + rel);
        PinJob made;
        made.icon = std::make_shared<IconStreamer::DecodedIcon>();
        try {
            made.done = m_core.threadPool().submit([out = made.icon, id, file, hb]() {
                try {
                    CardsCatalog::decodeCardIcon(*out, id, file, hb);
                    while (out->w >= 200) halve(*out);
                } catch (...) {
                    out->w = 0;
                }
            });
        } catch (...) {
            return meanwhile();
        }
        m_pinJobs.emplace(id, std::move(made));
        return meanwhile();
    }
    if (job->second.done.valid() && job->second.done.wait_for(std::chrono::seconds(0)) != std::future_status::ready)
        return meanwhile();
    const auto icon = job->second.icon;
    m_pinJobs.erase(job);
    auto tex = std::make_unique<nxui::Texture>();
    if (icon->w <= 0 || !tex->loadFromPixels(app().gpu(), app().renderer(), icon->rgba.data(), icon->w, icon->h))
        tex.reset();
    m_pinIcons[id] = std::move(tex);
    return dockIcon(item);
}

void CardsHomeActivity::activateDock(int pin) {
    const auto& c = m_core.config().cards;
    if (pin < 0 || pin >= pinCount())
        return;
    const Item item = c.dock[static_cast<std::size_t>(pin)];
    // The return comes back here, though opening it goes to its own tab first.
    m_launchOrigin.valid = true;
    m_launchOrigin.page = m_page;
    m_launchOrigin.focusId = m_selected >= 0 && m_selected < m_catalog.count() ? m_catalog.at(m_selected).app.titleId : 0;
    m_launchOrigin.panel = m_panelIndex;
    m_launchOriginAt = m_time;
    if (pages::isSystemId(item.id)) { // it opens right here
        noteUse(item.id);
        openSystemTile(item.id);
        m_launchOrigin.valid = m_launching || m_leaving; // a window of the menu: there is nothing to come back from
        return;
    }
    int index = m_catalog.indexOf(item.id);
    if (index < 0) {
        const int moved = c.movedPage(item.id), page = moved >= 0 ? moved : item.page;
        const int was = m_page, wasOn = m_selected;
        if (page != m_page) {
            m_pageQuiet = true;
            goToPage(page, 0);
            m_pageQuiet = false;
        }
        index = findCard(item.id); // in the row, or only in the library
        if (index < 0) {
            if (was != m_page) {
                m_pageQuiet = true;
                goToPage(was, 0);
                m_pageQuiet = false;
                m_selected = std::clamp(wasOn, 0, std::max(0, m_catalog.count() - 1));
                m_scroll = static_cast<float>(m_selected);
            }
            m_panelZone = true;
            m_audio.playSfx(Sfx::ToggleOff);
            auto& t = nxui::I18n::instance();
            showToast(m_catalog.loading() || m_catalog.scanningFiles() ? t.tr("cards.dock_wait", "Still looking for the software. Try again in a moment")
                                                                       : t.tr("cards.dock_missing", "This software is no longer on the console"), "home");
            return;
        }
    }
    m_selected = index;
    m_scroll = static_cast<float>(index);
    activateSelected();
}

void CardsHomeActivity::openDockMenu(int pin) {
    if (pin < 0 || pin >= pinCount() || !m_userSelect)
        return;
    auto& t = nxui::I18n::instance();
    const Item item = m_core.config().cards.dock[static_cast<std::size_t>(pin)];
    const int at = m_catalog.indexOf(item.id);
    m_audio.playSfx(Sfx::ModalShow);
    m_userSelect->show(at >= 0 ? m_catalog.at(at).app.title : item.name, t.tr("cards.dock_row", "Row under the games"),
                       {{t.tr("cards.open", "Open"), [this, pin]() { activateDock(pin); }, true},
                        {t.tr("cards.dock_remove", "Remove from the row"), [this, id = item.id]() {
                             pages::forgetDock(m_core.config().cards, id);
                             m_panelIndex = std::min(m_panelIndex, 3 + pinCount());
                             m_audio.playSfx(Sfx::ToggleOff);
                             saveConfig("cards dock");
                         }, true},
                        {t.tr("button.cancel", "Cancel"), []() {}, true}}, 0, {});
    focusManager().setFocus(m_userSelect.get());
}

// In the + menu, also in the library: leave this card in the row, or take it out.
void CardsHomeActivity::addDockOption() {
    auto& t = nxui::I18n::instance();
    const auto& dock = m_core.config().cards.dock;
    const std::uint64_t id = m_cardOptTitleId;
    const bool there = std::any_of(dock.begin(), dock.end(), [id](const Item& d) { return d.id == id; });
    CardOptionItem item;
    item.label = there ? t.tr("cards.dock_remove", "Remove from the row") : t.tr("cards.dock_add", "Keep below");
    item.about = there ? t.tr("cards.dock_remove_desc", "It is no longer next to Settings and Power")
                       : t.tr("cards.dock_add_desc", "Next to Settings and Power, in every tab");
    item.icon = "home";
    item.group = 1;
    item.run = [this, id, there]() {
        auto& tr = nxui::I18n::instance();
        auto& c = m_core.config().cards;
        m_cardOptReturn.valid = false;
        closeCardOptions();
        if (there) {
            pages::forgetDock(c, id);
        } else if (pinCount() >= AppConfig::CardsPrefs::kDockMost) {
            m_audio.playSfx(Sfx::ToggleOff);
            showToast(tr.tr("cards.dock_full", "Up to 5 icons fit here. Remove one first"), "home");
            return;
        } else if (const int at = m_catalog.indexOf(id); at >= 0) {
            c.dock.push_back(dockItemOf(m_catalog.at(at)));
            showToast(tr.tr("cards.dock_added", "It is now next to Settings and Power"), "home");
        }
        saveConfig("cards dock");
    };
    m_cardOptItems.push_back(std::move(item));
}

} // namespace cards
