// License: GPLv3
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0A00
#endif
#ifndef COBJMACROS
#define COBJMACROS
#endif
#ifndef INITGUID
#define INITGUID
#endif

#include "dwrite-bridge.h"

#include <windows.h>
#include <objbase.h>
#include <dwrite_2.h>
#include <ctype.h>
#include <stdlib.h>
#include <string.h>

typedef struct DWFontEntry {
    DWFontInfo info;
    IDWriteFont *font;
} DWFontEntry;

static struct {
    bool initialized;
    IDWriteFactory *factory;
    IDWriteFontCollection *collection;
    DWFontEntry *entries;
    DWFontInfo *infos;
    size_t count;
    size_t capacity;
} g_dw = {0};

static char *
wide_to_utf8(const WCHAR *w) {
    if (!w) return strdup("");
    int n = WideCharToMultiByte(CP_UTF8, 0, w, -1, NULL, 0, NULL, NULL);
    if (n <= 0) return strdup("");
    char *s = calloc((size_t)n, 1);
    if (!s) return NULL;
    if (!WideCharToMultiByte(CP_UTF8, 0, w, -1, s, n, NULL, NULL)) {
        free(s);
        return strdup("");
    }
    return s;
}

static char *
localized_string_to_utf8(IDWriteLocalizedStrings *strings) {
    if (!strings) return strdup("");
    UINT32 idx = 0;
    BOOL exists = FALSE;
    if (FAILED(IDWriteLocalizedStrings_FindLocaleName(strings, L"en-us", &idx, &exists)) || !exists) {
        idx = 0;
    }
    UINT32 len = 0;
    if (FAILED(IDWriteLocalizedStrings_GetStringLength(strings, idx, &len)) || len == 0) {
        return strdup("");
    }
    WCHAR *wbuf = calloc((size_t)len + 1, sizeof(WCHAR));
    if (!wbuf) return strdup("");
    char *ans = NULL;
    if (SUCCEEDED(IDWriteLocalizedStrings_GetString(strings, idx, wbuf, len + 1))) {
        ans = wide_to_utf8(wbuf);
    }
    free(wbuf);
    return ans ? ans : strdup("");
}

static char *
get_info_string(IDWriteFont *font, DWRITE_INFORMATIONAL_STRING_ID id) {
    IDWriteLocalizedStrings *strings = NULL;
    BOOL exists = FALSE;
    if (FAILED(IDWriteFont_GetInformationalStrings(font, id, &strings, &exists)) || !exists || !strings) {
        return strdup("");
    }
    char *ans = localized_string_to_utf8(strings);
    IDWriteLocalizedStrings_Release(strings);
    return ans;
}

static int
dw_weight_to_fc(DWRITE_FONT_WEIGHT w) {
    if (w <= 150) return DW_FC_WEIGHT_THIN;
    if (w <= 250) return DW_FC_WEIGHT_EXTRALIGHT;
    if (w <= 350) return DW_FC_WEIGHT_LIGHT;
    if (w <= 450) return DW_FC_WEIGHT_REGULAR;
    if (w <= 550) return DW_FC_WEIGHT_MEDIUM;
    if (w <= 650) return DW_FC_WEIGHT_SEMIBOLD;
    if (w <= 750) return DW_FC_WEIGHT_BOLD;
    if (w <= 850) return DW_FC_WEIGHT_EXTRABOLD;
    return DW_FC_WEIGHT_BLACK;
}

static int
dw_style_to_fc(DWRITE_FONT_STYLE s) {
    switch (s) {
        case DWRITE_FONT_STYLE_ITALIC: return DW_FC_SLANT_ITALIC;
        case DWRITE_FONT_STYLE_OBLIQUE: return DW_FC_SLANT_OBLIQUE;
        default: return DW_FC_SLANT_ROMAN;
    }
}

static int
dw_stretch_to_fc(DWRITE_FONT_STRETCH st) {
    switch (st) {
        case DWRITE_FONT_STRETCH_ULTRA_CONDENSED: return 50;
        case DWRITE_FONT_STRETCH_EXTRA_CONDENSED: return 63;
        case DWRITE_FONT_STRETCH_CONDENSED: return 75;
        case DWRITE_FONT_STRETCH_SEMI_CONDENSED: return 87;
        case DWRITE_FONT_STRETCH_SEMI_EXPANDED: return 113;
        case DWRITE_FONT_STRETCH_EXPANDED: return 125;
        case DWRITE_FONT_STRETCH_EXTRA_EXPANDED: return 150;
        case DWRITE_FONT_STRETCH_ULTRA_EXPANDED: return 200;
        default: return DW_FC_WIDTH_NORMAL;
    }
}

static int
strcasecmp_ascii(const char *a, const char *b) {
    if (!a) a = "";
    if (!b) b = "";
    while (*a && *b) {
        int ca = tolower((unsigned char)*a);
        int cb = tolower((unsigned char)*b);
        if (ca != cb) return ca - cb;
        a++;
        b++;
    }
    return tolower((unsigned char)*a) - tolower((unsigned char)*b);
}

static bool
extract_font_file_path(IDWriteFontFace *face, char **out_path, uint32_t *out_index) {
    UINT32 num_files = 0;
    if (FAILED(IDWriteFontFace_GetFiles(face, &num_files, NULL)) || num_files == 0) return false;
    IDWriteFontFile *files[4] = {0};
    UINT32 fetch = num_files > 4 ? 4 : num_files;
    if (FAILED(IDWriteFontFace_GetFiles(face, &fetch, files)) || !files[0]) return false;

    bool ok = false;
    const void *ref_key = NULL;
    UINT32 ref_key_size = 0;
    IDWriteFontFileLoader *loader = NULL;
    if (SUCCEEDED(IDWriteFontFile_GetReferenceKey(files[0], &ref_key, &ref_key_size)) &&
        SUCCEEDED(IDWriteFontFile_GetLoader(files[0], &loader)) && loader) {
        IDWriteLocalFontFileLoader *local_loader = NULL;
        if (SUCCEEDED(IUnknown_QueryInterface(loader, &IID_IDWriteLocalFontFileLoader, (void **)&local_loader)) && local_loader) {
            UINT32 path_len = 0;
            if (SUCCEEDED(IDWriteLocalFontFileLoader_GetFilePathLengthFromKey(local_loader, ref_key, ref_key_size, &path_len)) && path_len > 0) {
                WCHAR *wpath = calloc((size_t)path_len + 1, sizeof(WCHAR));
                if (wpath) {
                    if (SUCCEEDED(IDWriteLocalFontFileLoader_GetFilePathFromKey(local_loader, ref_key, ref_key_size, wpath, path_len + 1))) {
                        *out_path = wide_to_utf8(wpath);
                        *out_index = (uint32_t)IDWriteFontFace_GetIndex(face);
                        ok = (*out_path != NULL && (*out_path)[0] != 0);
                    }
                    free(wpath);
                }
            }
            IDWriteLocalFontFileLoader_Release(local_loader);
        }
        IDWriteFontFileLoader_Release(loader);
    }

    for (UINT32 i = 0; i < fetch; i++) {
        if (files[i]) IDWriteFontFile_Release(files[i]);
    }
    return ok;
}

bool
dwrite_init(void) {
    if (g_dw.initialized) return true;

    CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);

    HRESULT hr = DWriteCreateFactory(
        DWRITE_FACTORY_TYPE_SHARED,
        &IID_IDWriteFactory,
        (IUnknown **)&g_dw.factory);
    if (FAILED(hr) || !g_dw.factory) return false;

    hr = IDWriteFactory_GetSystemFontCollection(g_dw.factory, &g_dw.collection, FALSE);
    if (FAILED(hr) || !g_dw.collection) {
        IDWriteFactory_Release(g_dw.factory);
        g_dw.factory = NULL;
        return false;
    }

    UINT32 fam_count = IDWriteFontCollection_GetFontFamilyCount(g_dw.collection);
    g_dw.capacity = (size_t)fam_count * 4 + 64;
    g_dw.entries = calloc(g_dw.capacity, sizeof(DWFontEntry));
    if (!g_dw.entries) {
        dwrite_shutdown();
        return false;
    }

    for (UINT32 fi = 0; fi < fam_count; fi++) {
        IDWriteFontFamily *family = NULL;
        if (FAILED(IDWriteFontCollection_GetFontFamily(g_dw.collection, fi, &family)) || !family) continue;

        IDWriteLocalizedStrings *fam_names = NULL;
        char *fam_utf8 = NULL;
        if (SUCCEEDED(IDWriteFontFamily_GetFamilyNames(family, &fam_names)) && fam_names) {
            fam_utf8 = localized_string_to_utf8(fam_names);
            IDWriteLocalizedStrings_Release(fam_names);
        }
        if (!fam_utf8 || !fam_utf8[0]) {
            free(fam_utf8);
            IDWriteFontFamily_Release(family);
            continue;
        }

        UINT32 font_count = IDWriteFontFamily_GetFontCount(family);
        for (UINT32 j = 0; j < font_count; j++) {
            IDWriteFont *font = NULL;
            if (FAILED(IDWriteFontFamily_GetFont(family, j, &font)) || !font) continue;

            // Skip synthesized bold/oblique duplicates so we only index real faces
            if (IDWriteFont_GetSimulations(font) != DWRITE_FONT_SIMULATIONS_NONE) {
                IDWriteFont_Release(font);
                continue;
            }

            IDWriteFontFace *face = NULL;
            if (FAILED(IDWriteFont_CreateFontFace(font, &face)) || !face) {
                IDWriteFont_Release(font);
                continue;
            }

            char *path = NULL;
            uint32_t face_idx = 0;
            if (!extract_font_file_path(face, &path, &face_idx)) {
                IDWriteFontFace_Release(face);
                IDWriteFont_Release(font);
                continue;
            }

            bool is_mono = false;
            IDWriteFont1 *font1 = NULL;
            if (SUCCEEDED(IUnknown_QueryInterface(font, &IID_IDWriteFont1, (void **)&font1)) && font1) {
                is_mono = IDWriteFont1_IsMonospacedFont(font1) ? true : false;
                IDWriteFont1_Release(font1);
            }

            bool is_color = false;
            IDWriteFontFace2 *face2 = NULL;
            if (SUCCEEDED(IUnknown_QueryInterface(face, &IID_IDWriteFontFace2, (void **)&face2)) && face2) {
                is_color = IDWriteFontFace2_IsColorFont(face2) ? true : false;
                IDWriteFontFace2_Release(face2);
            }
            IDWriteFontFace_Release(face);

            IDWriteLocalizedStrings *face_names = NULL;
            char *style_utf8 = NULL;
            if (SUCCEEDED(IDWriteFont_GetFaceNames(font, &face_names)) && face_names) {
                style_utf8 = localized_string_to_utf8(face_names);
                IDWriteLocalizedStrings_Release(face_names);
            }
            if (!style_utf8) style_utf8 = strdup("Regular");

            char *full_utf8 = get_info_string(font, DWRITE_INFORMATIONAL_STRING_FULL_NAME);
            if (!full_utf8 || !full_utf8[0]) {
                free(full_utf8);
                full_utf8 = strdup(fam_utf8);
            }
            char *ps_utf8 = get_info_string(font, DWRITE_INFORMATIONAL_STRING_POSTSCRIPT_NAME);

            if (g_dw.count >= g_dw.capacity) {
                size_t new_cap = g_dw.capacity * 2;
                DWFontEntry *grown = realloc(g_dw.entries, new_cap * sizeof(DWFontEntry));
                if (!grown) {
                    free(path);
                    free(style_utf8);
                    free(full_utf8);
                    free(ps_utf8);
                    IDWriteFont_Release(font);
                    continue;
                }
                g_dw.entries = grown;
                g_dw.capacity = new_cap;
            }

            DWFontEntry *e = &g_dw.entries[g_dw.count++];
            memset(e, 0, sizeof(*e));
            e->font = font; // keep ref for HasCharacter fallback queries
            e->info.path = path;
            e->info.index = face_idx;
            e->info.family = strdup(fam_utf8);
            e->info.full_name = full_utf8;
            e->info.postscript_name = ps_utf8 ? ps_utf8 : strdup("");
            e->info.style = style_utf8;
            e->info.weight = dw_weight_to_fc(IDWriteFont_GetWeight(font));
            e->info.slant = dw_style_to_fc(IDWriteFont_GetStyle(font));
            e->info.width = dw_stretch_to_fc(IDWriteFont_GetStretch(font));
            e->info.spacing = is_mono ? DW_FC_MONO : DW_FC_PROPORTIONAL;
            e->info.is_color = is_color;
            e->info.is_variable = false;
        }

        free(fam_utf8);
        IDWriteFontFamily_Release(family);
    }

    g_dw.infos = calloc(g_dw.count > 0 ? g_dw.count : 1, sizeof(DWFontInfo));
    if (g_dw.infos) {
        for (size_t i = 0; i < g_dw.count; i++) g_dw.infos[i] = g_dw.entries[i].info;
    }

    g_dw.initialized = true;
    return true;
}

void
dwrite_shutdown(void) {
    if (g_dw.entries) {
        for (size_t i = 0; i < g_dw.count; i++) {
            DWFontEntry *e = &g_dw.entries[i];
            free(e->info.path);
            free(e->info.family);
            free(e->info.full_name);
            free(e->info.postscript_name);
            free(e->info.style);
            if (e->font) IDWriteFont_Release(e->font);
        }
        free(g_dw.entries);
    }
    free(g_dw.infos);
    if (g_dw.collection) IDWriteFontCollection_Release(g_dw.collection);
    if (g_dw.factory) IDWriteFactory_Release(g_dw.factory);
    memset(&g_dw, 0, sizeof(g_dw));
}

void
dwrite_list_fonts(const DWFontInfo **out_fonts, size_t *out_count) {
    if (!g_dw.initialized) dwrite_init();
    if (out_fonts) *out_fonts = g_dw.infos;
    if (out_count) *out_count = g_dw.count;
}

static int
style_distance(const DWFontInfo *f, bool bold, bool italic) {
    int target_weight = bold ? DW_FC_WEIGHT_BOLD : DW_FC_WEIGHT_REGULAR;
    int wdiff = abs(f->weight - target_weight);
    int sdiff = 0;
    if (italic) {
        sdiff = (f->slant == DW_FC_SLANT_ITALIC) ? 0 : ((f->slant == DW_FC_SLANT_OBLIQUE) ? 20 : 500);
    } else {
        sdiff = (f->slant == DW_FC_SLANT_ROMAN) ? 0 : 500;
    }
    int width_diff = abs(f->width - DW_FC_WIDTH_NORMAL);
    return wdiff * 2 + sdiff + width_diff;
}

static const DWFontInfo *
match_exact_family(const char *family, bool bold, bool italic, int spacing) {
    const DWFontInfo *best = NULL;
    int best_score = INT_MAX;
    for (size_t i = 0; i < g_dw.count; i++) {
        const DWFontInfo *f = &g_dw.infos[i];
        if (strcasecmp_ascii(f->family, family) != 0) continue;
        if (spacing >= DW_FC_MONO && f->spacing < DW_FC_MONO) continue;
        int score = style_distance(f, bold, italic);
        if (score < best_score) {
            best_score = score;
            best = f;
        }
    }
    return best;
}

const DWFontInfo *
dwrite_match_font(const char *family, bool bold, bool italic, int spacing) {
    if (!g_dw.initialized && !dwrite_init()) return NULL;
    if (g_dw.count == 0) return NULL;

    bool want_mono = (!family || !family[0] || strcasecmp_ascii(family, "monospace") == 0 ||
                      strcasecmp_ascii(family, "mono") == 0 || spacing >= DW_FC_MONO);

    if (family && family[0] && strcasecmp_ascii(family, "monospace") != 0 &&
        strcasecmp_ascii(family, "mono") != 0 && strcasecmp_ascii(family, "sans-serif") != 0 &&
        strcasecmp_ascii(family, "serif") != 0) {
        const DWFontInfo *m = match_exact_family(family, bold, italic, spacing);
        if (m) return m;
        // Retry without spacing restriction if exact family exists
        if (spacing >= 0) {
            m = match_exact_family(family, bold, italic, -1);
            if (m) return m;
        }
    }

    if (want_mono) {
        static const char *const mono_prefs[] = {
            "Cascadia Mono", "Cascadia Code", "Consolas", "Lucida Console", "Courier New", NULL};
        for (int k = 0; mono_prefs[k]; k++) {
            const DWFontInfo *m = match_exact_family(mono_prefs[k], bold, italic, -1);
            if (m) return m;
        }
        // Any monospaced font
        const DWFontInfo *best = NULL;
        int best_score = INT_MAX;
        for (size_t i = 0; i < g_dw.count; i++) {
            const DWFontInfo *f = &g_dw.infos[i];
            if (f->spacing < DW_FC_MONO) continue;
            int score = style_distance(f, bold, italic);
            if (score < best_score) {
                best_score = score;
                best = f;
            }
        }
        if (best) return best;
    } else if (family && strcasecmp_ascii(family, "serif") == 0) {
        const DWFontInfo *m = match_exact_family("Georgia", bold, italic, -1);
        if (m) return m;
        m = match_exact_family("Times New Roman", bold, italic, -1);
        if (m) return m;
    } else {
        const DWFontInfo *m = match_exact_family("Segoe UI", bold, italic, -1);
        if (m) return m;
    }

    return &g_dw.infos[0];
}

const DWFontInfo *
dwrite_match_postscript_name(const char *psname) {
    if (!g_dw.initialized && !dwrite_init()) return NULL;
    if (!psname || !psname[0]) return NULL;
    for (size_t i = 0; i < g_dw.count; i++) {
        if (strcasecmp_ascii(g_dw.infos[i].postscript_name, psname) == 0) {
            return &g_dw.infos[i];
        }
    }
    for (size_t i = 0; i < g_dw.count; i++) {
        if (strcasecmp_ascii(g_dw.infos[i].full_name, psname) == 0) {
            return &g_dw.infos[i];
        }
    }
    return NULL;
}

bool
dwrite_font_has_codepoint(const DWFontInfo *font, uint32_t codepoint) {
    if (!font || !g_dw.initialized || !g_dw.infos) return false;
    if (font < g_dw.infos || font >= g_dw.infos + g_dw.count) return false;
    size_t idx = (size_t)(font - g_dw.infos);
    if (!g_dw.entries[idx].font) return false;
    BOOL exists = FALSE;
    return SUCCEEDED(IDWriteFont_HasCharacter(g_dw.entries[idx].font, codepoint, &exists)) && exists;
}

const DWFontInfo *
dwrite_match_fallback(uint32_t codepoint, bool bold, bool italic, bool prefer_color) {
    if (!g_dw.initialized && !dwrite_init()) return NULL;

    // Preferred Windows fallback families (Color Emoji, CJK, Symbols)
    static const char *const color_prefs[] = {"Segoe UI Emoji", "Segoe UI Symbol", NULL};
    static const char *const general_prefs[] = {
        "Cascadia Mono", "Consolas", "Microsoft YaHei UI", "Microsoft YaHei",
        "Yu Gothic UI", "Malgun Gothic", "Segoe UI Symbol", "Segoe UI", "Arial Unicode MS", NULL};

    if (prefer_color) {
        for (int k = 0; color_prefs[k]; k++) {
            const DWFontInfo *m = match_exact_family(color_prefs[k], false, false, -1);
            if (m && dwrite_font_has_codepoint(m, codepoint)) return m;
        }
        // Any color font that has the codepoint
        for (size_t i = 0; i < g_dw.count; i++) {
            if (g_dw.infos[i].is_color && dwrite_font_has_codepoint(&g_dw.infos[i], codepoint)) {
                return &g_dw.infos[i];
            }
        }
    }

    for (int k = 0; general_prefs[k]; k++) {
        const DWFontInfo *m = match_exact_family(general_prefs[k], bold, italic, -1);
        if (m && dwrite_font_has_codepoint(m, codepoint)) return m;
    }

    // Full scan across all installed system fonts, picking best style match
    const DWFontInfo *best = NULL;
    int best_score = INT_MAX;
    for (size_t i = 0; i < g_dw.count; i++) {
        const DWFontInfo *f = &g_dw.infos[i];
        if (!dwrite_font_has_codepoint(f, codepoint)) continue;
        int score = style_distance(f, bold, italic);
        if (prefer_color && !f->is_color) score += 2000;
        if (!prefer_color && f->is_color) score += 1000;
        if (score < best_score) {
            best_score = score;
            best = f;
        }
    }
    return best;
}
