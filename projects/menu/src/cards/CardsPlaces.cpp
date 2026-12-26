// CardsHomeActivity: where one is, for the music of each place (3.0). The names
// are the ones of the files in Prisma HOME/Musica por apartado (PrismaFolder.cpp
// writes them in a note there): a new place goes in both.
#include "cards/CardsHomeActivity.hpp"
#include "core/PrismaFolder.hpp"
#include "home/HomeCore.hpp"
#include <nxui/core/I18n.hpp>

namespace cards {

void CardsHomeActivity::tellPlace() {
    const char* tab = prisma::tabName(m_page);
    home::HomeAudio::Places at{nullptr, nullptr, tab};
    const bool sheet = m_sheet.isOpen() && !m_sheet.isClosing();
    if (sheet && m_subSheetTitle == nxui::I18n::instance().tr("cards.set_menu_music", "Menu music") && m_sheet.title() == m_subSheetTitle) {
        at = {}; // choosing the menu's music: that is what has to sound
#ifdef SWITCHU_MENU
    } else if (m_send.open || m_recv.open) {
        at[0] = "Enviar y recibir";
    } else if (storageOpen()) {
        at = {"Almacenamiento", "Ajustes", tab};
    } else if (activityOpen()) {
        at[0] = "Actividad";
#endif
    } else if (wifiOpen()) {
        at = {"Internet", "Ajustes", tab};
    } else if (screenOpen()) {
        at[1] = "Ajustes";
    } else if (sheet && m_sheet.inSettings()) {
        at[1] = "Ajustes";
        const std::string key = m_sheet.sectionKey();
        if (key == "pads" || key == "buttons") at[0] = "Mandos";
        else if (key == "updates") at[0] = "Actualizaciones";
        else if (key == "storage" || key == "drive") at[0] = "Almacenamiento";
        else if (key == "connections" || key == "bluetooth" || key == "devices") at[0] = "Internet";
    } else if (sheet && onlineSheetOpen()) {
        at[0] = "Jugar en linea";
    } else if (m_shareOpen) {
        at[0] = "Galeria";
    } else if (m_musicSheet.isOpen()) {
        at[0] = "Musica";
    } else if (m_newsSheet.isOpen()) {
        at[0] = "Noticias";
    } else if (m_libraryOpen) {
        at[0] = "Biblioteca";
    }
    m_core.audioServices().setPlace(at);
}

} // namespace cards
