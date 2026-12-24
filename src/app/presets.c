#include "app/presets.h"

#define SCREEN UNIT_PX, 72, CM_RGB
#define INK 300, CM_CMYK

static const Preset screen[] = {
    { "HD", 1280, 720, SCREEN }, { "Full HD", 1920, 1080, SCREEN }, { "WUXGA 16:10", 1920, 1200, SCREEN }, { "QHD", 2560, 1440, SCREEN },
    { "Ultrawide 21:9", 3440, 1440, SCREEN }, { "4K UHD", 3840, 2160, SCREEN }, { "5K", 5120, 2880, SCREEN }, { "8K UHD", 7680, 4320, SCREEN },
    { "preset.phone", 1080, 2400, SCREEN }, { "preset.tablet", 2048, 2732, SCREEN }, { "preset.web", 1440, 1024, SCREEN },
};
static const Preset print[] = {
    { "A2", 420, 594, UNIT_MM, INK }, { "A3", 297, 420, UNIT_MM, INK }, { "A4", 210, 297, UNIT_MM, INK }, { "A5", 148, 210, UNIT_MM, INK }, { "A6", 105, 148, UNIT_MM, INK },
    { "B4", 250, 353, UNIT_MM, INK }, { "B5", 176, 250, UNIT_MM, INK },
    { "preset.letter", 8.5, 11, UNIT_IN, INK }, { "preset.legal", 8.5, 14, UNIT_IN, INK }, { "preset.tabloid", 11, 17, UNIT_IN, INK },
    { "preset.card", 85, 55, UNIT_MM, INK }, { "preset.postcard", 148, 105, UNIT_MM, INK }, { "preset.poster", 50, 70, UNIT_CM, INK }, { "preset.leaflet", 99, 210, UNIT_MM, INK },
};
static const Preset social[] = {
    { "Instagram 1:1", 1080, 1080, SCREEN }, { "Instagram 4:5", 1080, 1350, SCREEN }, { "Story / Reel / TikTok", 1080, 1920, SCREEN },
    { "preset.thumbnail", 1280, 720, SCREEN }, { "preset.youtube.banner", 2560, 1440, SCREEN }, { "preset.x.header", 1500, 500, SCREEN },
    { "Pinterest 2:3", 1000, 1500, SCREEN }, { "preset.link", 1200, 630, SCREEN }, { "preset.linkedin", 1584, 396, SCREEN }, { "preset.twitch", 1200, 480, SCREEN },
};
static const Preset film[] = {
    { "UHD 16:9", 3840, 2160, SCREEN }, { "DCI 2K Flat 1.85:1", 1998, 1080, SCREEN }, { "DCI 2K Scope 2.39:1", 2048, 858, SCREEN },
    { "DCI 4K Flat 1.85:1", 3996, 2160, SCREEN }, { "DCI 4K Scope 2.39:1", 4096, 1716, SCREEN }, { "DCI 4K Full", 4096, 2160, SCREEN },
    { "Univisium 2:1", 3840, 1920, SCREEN }, { "Academy 1.37:1", 2960, 2160, SCREEN }, { "preset.vertical", 1080, 1920, SCREEN }, { "Full Dome 1:1", 4096, 4096, SCREEN },
    { "HDV 1080", 1440, 1080, SCREEN, 4 / 3. }, { "Anamorphic 2x", 1828, 1556, SCREEN, 2 }, { "D1/DV NTSC", 720, 480, SCREEN, 10 / 11. }, { "D1/DV PAL", 720, 576, SCREEN, 59 / 54. },
};
static const Preset photo[] = {
    { "10 \xC3\x97 15", 10, 15, UNIT_CM, 300, CM_RGB }, { "13 \xC3\x97 18", 13, 18, UNIT_CM, 300, CM_RGB }, { "15 \xC3\x97 20", 15, 20, UNIT_CM, 300, CM_RGB },
    { "20 \xC3\x97 25", 20, 25, UNIT_CM, 300, CM_RGB }, { "20 \xC3\x97 30", 20, 30, UNIT_CM, 300, CM_RGB }, { "30 \xC3\x97 40", 30, 40, UNIT_CM, 300, CM_RGB },
    { "preset.photo.32", 6000, 4000, UNIT_PX, 300, CM_RGB }, { "preset.photo.43", 5184, 3888, UNIT_PX, 300, CM_RGB }, { "preset.passport", 35, 45, UNIT_MM, 300, CM_RGB },
};
static const Preset comic[] = {
    { "preset.comic.us", 6.875, 10.4375, UNIT_IN, INK }, { "preset.comic.bd", 240, 320, UNIT_MM, INK },
    { "preset.manga.b4", 257, 364, UNIT_MM, 600, CM_GRAY }, { "preset.manga.b5", 182, 257, UNIT_MM, 600, CM_GRAY }, { "preset.manga.ink", 182, 257, UNIT_MM, 1200, CM_BITMAP },
    { "Webtoon", 1600, 10000, UNIT_PX, 72, CM_RGB }, { "preset.childrens", 21, 21, UNIT_CM, INK }, { "preset.cover", 1600, 2560, UNIT_PX, 72, CM_RGB }, { "preset.cards", 63, 88, UNIT_MM, INK },
};
static const Preset icons[] = {
    { "16", 16, 16, SCREEN }, { "32", 32, 32, SCREEN }, { "48", 48, 48, SCREEN }, { "64", 64, 64, SCREEN }, { "128", 128, 128, SCREEN },
    { "256 (Windows)", 256, 256, SCREEN }, { "512 (Android)", 512, 512, SCREEN }, { "1024 (iOS, macOS)", 1024, 1024, SCREEN }, { "preset.emoji", 128, 128, SCREEN },
};
static const Preset ratios[] = {
    { "1:1", 1, 1, SCREEN }, { "5:4", 5, 4, SCREEN }, { "4:3", 4, 3, SCREEN }, { "7:5", 7, 5, SCREEN }, { "3:2", 3, 2, SCREEN }, { "16:10", 16, 10, SCREEN },
    { "16:9", 16, 9, SCREEN }, { "1.85:1", 1.85, 1, SCREEN }, { "2:1", 2, 1, SCREEN }, { "2.39:1", 2.39, 1, SCREEN }, { "21:9", 64, 27, SCREEN }, { "3:1", 3, 1, SCREEN },
    { "preset.golden", 1.618033988749895, 1, SCREEN }, { "preset.root2", 1.414213562373095, 1, SCREEN },
};

const PresetGroup preset_groups[] = {
    { "presets.screen", screen, COUNT(screen), false }, { "presets.print", print, COUNT(print), false }, { "presets.social", social, COUNT(social), false },
    { "presets.film", film, COUNT(film), false }, { "presets.photo", photo, COUNT(photo), false }, { "presets.comic", comic, COUNT(comic), false },
    { "presets.icons", icons, COUNT(icons), false }, { "presets.ratio", ratios, COUNT(ratios), true },
};
const int preset_group_count = COUNT(preset_groups);
