#pragma once
#include "../player/st64_types.h"
#include <string>

namespace st64 {

class Exporter {
public:
    static bool save_song(const Song& song, const std::string& path);
    static bool load_song(Song& song, const std::string& path);
    static bool load_gt2_sng(Song& song, const std::string& path);

    // Export clean, commented, ultra-fast 6502 assembly source (.asm)
    static bool export_asm(const Song& song, const std::string& path);

    // Export real PSID v2 (.sid) with built-in 6502 bytecode player
    static bool export_sid(const Song& song, const std::string& path);

    // Export runnable Commodore 64 executable (.prg) with BASIC SYS stub + raster IRQ bar
    static bool export_prg(const Song& song, const std::string& path);

    // Native Windows Explorer file dialogs
    static std::string dialog_open_sht();
    static std::string dialog_save_sht(const std::string& default_name = "song.sht");
    static std::string dialog_save_file(const char* title, const char* filter, const char* def_ext, const char* def_name);
};

} // namespace st64
