// License: GPLv3
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// Fontconfig-compatible numeric constants for DirectWrite font descriptors
#define DW_FC_WEIGHT_THIN       0
#define DW_FC_WEIGHT_EXTRALIGHT 40
#define DW_FC_WEIGHT_LIGHT      50
#define DW_FC_WEIGHT_REGULAR    80
#define DW_FC_WEIGHT_MEDIUM     100
#define DW_FC_WEIGHT_SEMIBOLD   180
#define DW_FC_WEIGHT_BOLD       200
#define DW_FC_WEIGHT_EXTRABOLD  205
#define DW_FC_WEIGHT_BLACK      210

#define DW_FC_SLANT_ROMAN       0
#define DW_FC_SLANT_ITALIC      100
#define DW_FC_SLANT_OBLIQUE     110

#define DW_FC_WIDTH_NORMAL      100

#define DW_FC_PROPORTIONAL      0
#define DW_FC_DUAL              90
#define DW_FC_MONO              100
#define DW_FC_CHARCELL          110

typedef struct DWFontInfo {
    char *path;
    uint32_t index;
    char *family;
    char *full_name;
    char *postscript_name;
    char *style;
    int weight;
    int slant;
    int width;
    int spacing;
    bool is_color;
    bool is_variable;
} DWFontInfo;

bool dwrite_init(void);
void dwrite_shutdown(void);

// Returns a read-only array of all enumerated system fonts.
void dwrite_list_fonts(const DWFontInfo **out_fonts, size_t *out_count);

// Match a font by family (supports "monospace", "sans-serif", "serif"), bold, italic, spacing (-1 = any).
// Returns pointer into the internal table (valid until dwrite_shutdown) or NULL.
const DWFontInfo *dwrite_match_font(const char *family, bool bold, bool italic, int spacing);

// Match a font by PostScript name.
const DWFontInfo *dwrite_match_postscript_name(const char *psname);

// Match a fallback font containing the given Unicode codepoint.
const DWFontInfo *dwrite_match_fallback(uint32_t codepoint, bool bold, bool italic, bool prefer_color);

// Check if a font entry at index contains the given codepoint.
bool dwrite_font_has_codepoint(const DWFontInfo *font, uint32_t codepoint);
