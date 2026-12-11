// License: GPLv3
// Native Windows DirectWrite font discovery backend (replaces kitty/fontconfig.c on Windows).

#include "dwrite-bridge.h"
#include "../cleanup.h"
#include "../data-types.h"
#include "../font-select.h"
#include "../fonts.h"
#include "../freetype_render_ui_text.h"
#include "../state.h"
#include <stdlib.h>
#include <string.h>

static struct {
    PyObject *face, *descriptor;
    char *path;
    bool face_failed;
} builtin_nerd_font = {0};

static void
clear_builtin_nerd_font(void) {
    Py_CLEAR(builtin_nerd_font.face);
    Py_CLEAR(builtin_nerd_font.descriptor);
    free(builtin_nerd_font.path);
    builtin_nerd_font.path = NULL;
    builtin_nerd_font.face_failed = false;
}

static void
finalize(void) {
    fs_finalize_selection();
    clear_builtin_nerd_font();
    dwrite_shutdown();
}

static const char *
pyspacing(int val) {
    switch (val) {
        case DW_FC_PROPORTIONAL: return "PROPORTIONAL";
        case DW_FC_DUAL: return "DUAL";
        case DW_FC_MONO: return "MONO";
        case DW_FC_CHARCELL: return "CHARCELL";
        default: return "PROPORTIONAL";
    }
}

static PyObject *
dw_info_as_dict(const DWFontInfo *info) {
    if (!info) {
        PyErr_SetString(PyExc_ValueError, "No matching DirectWrite font found");
        return NULL;
    }
    RAII_PyObject(ans, PyDict_New());
    if (!ans) return NULL;
#define S(k, v)                                              \
    do {                                                     \
        RAII_PyObject(_val, (v));                            \
        if (!_val || PyDict_SetItemString(ans, k, _val) != 0) return NULL; \
    } while (0)

    S("descriptor_type", PyUnicode_FromString("fontconfig"));
    S("path", PyUnicode_FromString(info->path ? info->path : ""));
    S("index", PyLong_FromUnsignedLong(info->index));
    S("family", PyUnicode_FromString(info->family ? info->family : ""));
    S("full_name", PyUnicode_FromString(info->full_name ? info->full_name : ""));
    S("postscript_name", PyUnicode_FromString(info->postscript_name ? info->postscript_name : ""));
    S("style", PyUnicode_FromString(info->style ? info->style : ""));
    S("weight", PyLong_FromLong(info->weight));
    S("slant", PyLong_FromLong(info->slant));
    S("width", PyLong_FromLong(info->width));
    S("spacing", PyUnicode_FromString(pyspacing(info->spacing)));
    S("color", Py_NewRef(info->is_color ? Py_True : Py_False));
    S("variable", Py_NewRef(info->is_variable ? Py_True : Py_False));
    S("scalable", Py_NewRef(Py_True));
    S("outline", Py_NewRef(Py_True));
    S("hinting", Py_NewRef(Py_True));
    S("hintstyle", PyLong_FromLong(1));
    S("rgba", PyLong_FromLong(0));
    S("lcdfilter", PyLong_FromLong(0));
#undef S
    return Py_NewRef(ans);
}

static PyObject *
fc_list(PyObject UNUSED *self, PyObject *args, PyObject *kw) {
    int spacing = -1;
    int allow_bitmapped_fonts = 0;
    static char *kwlist[] = {"spacing", "allow_bitmapped_fonts", NULL};
    if (!PyArg_ParseTupleAndKeywords(args, kw, "|ip", kwlist, &spacing, &allow_bitmapped_fonts)) return NULL;
    (void)allow_bitmapped_fonts;

    const DWFontInfo *fonts = NULL;
    size_t count = 0;
    dwrite_list_fonts(&fonts, &count);

    RAII_PyObject(list, PyList_New(0));
    if (!list) return NULL;
    for (size_t i = 0; i < count; i++) {
        if (spacing >= 0 && fonts[i].spacing != spacing) continue;
        RAII_PyObject(d, dw_info_as_dict(&fonts[i]));
        if (!d) return NULL;
        if (PyList_Append(list, d) != 0) return NULL;
    }
    return PyList_AsTuple(list);
}

static PyObject *
fc_match(PyObject UNUSED *self, PyObject *args) {
    char *family = NULL;
    int bold = 0, italic = 0, spacing = DW_FC_MONO;
    if (!PyArg_ParseTuple(args, "|zppi", &family, &bold, &italic, &spacing)) return NULL;
    const DWFontInfo *m = dwrite_match_font(family, bold != 0, italic != 0, spacing);
    return dw_info_as_dict(m);
}

static PyObject *
fc_match_postscript_name(PyObject UNUSED *self, PyObject *args) {
    const char *psname = NULL;
    if (!PyArg_ParseTuple(args, "s", &psname)) return NULL;
    const DWFontInfo *m = dwrite_match_postscript_name(psname);
    if (!m) Py_RETURN_NONE;
    return dw_info_as_dict(m);
}

static PyObject *
fc_match_fallback(PyObject UNUSED *self, PyObject *args, PyObject *kw) {
    PyObject *text = NULL;
    int bold = 0, italic = 0, prefer_color = 0, use_candidate_cache = 1;
    static char *kwlist[] = {"text", "bold", "italic", "prefer_color", "use_candidate_cache", NULL};
    if (!PyArg_ParseTupleAndKeywords(args, kw, "U|pppp", kwlist, &text, &bold, &italic, &prefer_color, &use_candidate_cache)) return NULL;
    (void)use_candidate_cache;
    if (PyUnicode_GET_LENGTH(text) < 1) {
        PyErr_SetString(PyExc_ValueError, "text must not be empty");
        return NULL;
    }
    uint32_t ch = (uint32_t)PyUnicode_READ_CHAR(text, 0);
    const DWFontInfo *m = dwrite_match_fallback(ch, bold != 0, italic != 0, prefer_color != 0);
    if (!m) Py_RETURN_NONE;
    return dw_info_as_dict(m);
}

static PyObject *
add_font_file(PyObject UNUSED *self, PyObject *args) {
    const char *path = NULL;
    if (!PyArg_ParseTuple(args, "s", &path)) return NULL;
    (void)path;
    Py_RETURN_TRUE;
}

static PyObject *
clear_fallback_font_cache(PyObject UNUSED *self, PyObject UNUSED *args) {
    Py_RETURN_NONE;
}

PyObject *
specialize_font_descriptor(PyObject *base_descriptor, double font_sz_in_pts, double dpi_x, double dpi_y) {
    (void)font_sz_in_pts;
    (void)dpi_x;
    (void)dpi_y;
    PyObject *p = PyDict_GetItemString(base_descriptor, "path");
    PyObject *idx = PyDict_GetItemString(base_descriptor, "index");
    if (p == NULL) {
        PyErr_SetString(PyExc_ValueError, "Base descriptor has no path");
        return NULL;
    }
    if (idx == NULL) {
        PyErr_SetString(PyExc_ValueError, "Base descriptor has no index");
        return NULL;
    }
    RAII_PyObject(ans, PyDict_Copy(base_descriptor));
    if (!ans) return NULL;
    if (!PyDict_GetItemString(ans, "features")) {
        RAII_PyObject(empty, PyTuple_New(0));
        if (!empty || PyDict_SetItemString(ans, "features", empty) != 0) return NULL;
    }
    return Py_NewRef(ans);
}

static PyObject *
builtin_nerd_font_face(void) {
    if (!builtin_nerd_font.face && !builtin_nerd_font.face_failed && builtin_nerd_font.descriptor) {
        builtin_nerd_font.face = face_from_descriptor(builtin_nerd_font.descriptor, NULL);
        if (!builtin_nerd_font.face) {
            builtin_nerd_font.face_failed = true;
            if (PyErr_Occurred()) PyErr_Print();
        }
    }
    return builtin_nerd_font.face;
}

static bool
face_has_codepoint(const void *face, char_type cp) {
    return glyph_id_for_codepoint(face, cp) > 0;
}

bool
information_for_font_family(const char *family, bool bold, bool italic, FontConfigFace *ans) {
    memset(ans, 0, sizeof(*ans));
    const DWFontInfo *m = dwrite_match_font(family, bold, italic, -1);
    if (!m || !m->path) return false;
    ans->path = strdup(m->path);
    ans->index = (int)m->index;
    ans->hinting = 1;
    ans->hintstyle = 1;
    return ans->path != NULL;
}

bool
fallback_font(char_type ch, const char *family, bool bold, bool italic, bool prefer_color, FontConfigFace *ans) {
    (void)family;
    memset(ans, 0, sizeof(*ans));
    const DWFontInfo *m = dwrite_match_fallback((uint32_t)ch, bold, italic, prefer_color);
    if (!m || !m->path) return false;
    ans->path = strdup(m->path);
    ans->index = (int)m->index;
    ans->hinting = 1;
    ans->hintstyle = 1;
    return ans->path != NULL;
}

PyObject *
create_fallback_face(PyObject UNUSED *base_face, const ListOfChars *lc, bool bold, bool italic, bool emoji_presentation, FONTS_DATA_HANDLE fg) {
    if (!lc || lc->count == 0) return Py_NewRef(Py_None);

    // Try builtin Nerd Font first when the codepoint is present in it
    PyObject *nf = builtin_nerd_font_face();
    if (nf && face_has_codepoint(nf, lc->chars[0])) {
        ssize_t idx = -1;
        PyObject *q;
        while ((q = iter_fallback_faces(fg, &idx))) {
            if (q == nf || (builtin_nerd_font.descriptor && face_equals_descriptor(q, builtin_nerd_font.descriptor))) {
                return PyLong_FromSsize_t(idx);
            }
        }
        return Py_NewRef(nf);
    }

    const DWFontInfo *m = dwrite_match_fallback(lc->chars[0], bold, italic, emoji_presentation);
    if (!m) return Py_NewRef(Py_None);
    RAII_PyObject(desc, dw_info_as_dict(m));
    if (!desc) return NULL;

    ssize_t idx = -1;
    PyObject *q;
    while ((q = iter_fallback_faces(fg, &idx))) {
        if (face_equals_descriptor(q, desc)) {
            return PyLong_FromSsize_t(idx);
        }
    }
    return face_from_descriptor(desc, fg);
}

// font-select.c backend implementation {{{

static FSCandidate *
candidate_from_dw(FSContext *ctx, const DWFontInfo *info, bool from_match) {
    FSCandidate *c = fs_new_candidate(ctx);
    c->handle = (void *)info;
    c->from_match = from_match;
    c->path = info->path ? strdup(info->path) : NULL;
    c->family = info->family ? strdup(info->family) : NULL;
    c->style = info->style ? strdup(info->style) : NULL;
    c->full_name = info->full_name ? strdup(info->full_name) : NULL;
    c->postscript_name = info->postscript_name ? strdup(info->postscript_name) : NULL;
    c->index = (int)info->index;
    c->weight = info->weight;
    c->slant = info->slant;
    c->width = info->width;
    c->variable = info->is_variable;
    c->monospace = info->spacing == DW_FC_MONO || info->spacing == DW_FC_DUAL;
    c->spacing_is_mono = info->spacing == DW_FC_MONO;
    return c;
}

bool
fs_backend_init(FSContext *ctx) {
    if (!dwrite_init()) {
        fs_set_error(ctx, "Failed to initialize Windows DirectWrite");
        return false;
    }
    return true;
}

void
fs_backend_free_context_data(void *data) {
    free(data);
}

void
fs_backend_free_candidate(FSCandidate *c) {
    c->handle = NULL;
}

bool
fs_backend_list(FSContext *ctx, FSListKind kind, const char *name UNUSED, const char *key, bool monospaced, FSCandidateList *out) {
    const DWFontInfo *fonts = NULL;
    size_t count = 0;
    dwrite_list_fonts(&fonts, &count);

    for (size_t i = 0; i < count; i++) {
        const DWFontInfo *f = &fonts[i];
        if (monospaced && f->spacing != DW_FC_MONO) continue;
        const char *field = NULL;
        switch (kind) {
            case FS_LIST_FAMILY: field = f->family; break;
            case FS_LIST_FULL_NAME: field = f->full_name; break;
            case FS_LIST_POSTSCRIPT_NAME: field = f->postscript_name; break;
        }
        if (!field || !field[0]) continue;
        char *norm = fs_name_to_key(field);
        bool matched = norm && key && strcmp(norm, key) == 0;
        free(norm);
        if (matched) {
            fs_list_append(out, candidate_from_dw(ctx, f, false));
        }
    }
    return true;
}

const FSCandidate *
fs_backend_fc_match(FSContext *ctx, const char *family, bool bold, bool italic, int spacing) {
    const DWFontInfo *m = dwrite_match_font(family, bold, italic, spacing);
    if (!m) return NULL;
    return candidate_from_dw(ctx, m, true);
}

bool
fs_backend_fc_match_equal(const FSCandidate *a, const FSCandidate *b) {
    if (a == b) return true;
    if (!a || !b) return false;
    return a->handle == b->handle && a->index == b->index;
}

bool
fs_backend_font_tables(FSContext *ctx UNUSED, const FSCandidate *c, FSFontTables *out) {
    if (!c->path || !c->path[0]) return false;
    return fs_read_font_tables_from_file(c->path, c->index, out);
}

void
fs_backend_prepare_builtin_nerd_font(FSContext *ctx, FSBuiltinNerdFont *nf) {
    FSFontTables t = {0};
    if (!fs_read_font_tables_from_file(nf->path, 0, &t)) {
        fs_add_message(ctx, "Failed to read the builtin NERD font from: %s", nf->path);
        return;
    }
    fs_free_font_tables(&t);
    nf->hinting = true;
    nf->hint_style = 1;
    nf->prepared = true;
}

void
fs_backend_free_builtin_nerd_font(FSBuiltinNerdFont *nf UNUSED) {}

PyObject *
fs_backend_install_builtin_nerd_font(const FSBuiltinNerdFont *nf) {
    RAII_PyObject(d, Py_BuildValue(
        "{ss sO si ss si}",
        "descriptor_type", "fontconfig",
        "hinting", nf->hinting ? Py_True : Py_False,
        "hint_style", nf->hint_style,
        "path", nf->path,
        "index", 0));
    if (!d) return NULL;
    char *path = strdup(nf->path);
    if (!path) return PyErr_NoMemory();
    clear_builtin_nerd_font();
    builtin_nerd_font.path = path;
    builtin_nerd_font.descriptor = Py_NewRef(d);
    return Py_NewRef(d);
}

PyObject *
fs_backend_descriptor(const FSFont *f) {
    const DWFontInfo *info = (const DWFontInfo *)f->base->handle;
    RAII_PyObject(ans, dw_info_as_dict(info));
    if (!ans) return NULL;
    if (f->named_style > -1) {
        RAII_PyObject(ns, PyLong_FromLong(f->named_style));
        if (!ns || PyDict_SetItemString(ans, "named_style", ns) != 0) return NULL;
    }
    if (f->has_axes) {
        RAII_PyObject(axes, PyTuple_New(f->num_axes));
        if (!axes) return NULL;
        for (size_t i = 0; i < f->num_axes; i++) {
            PyObject *v = PyFloat_FromDouble(f->axes[i].value);
            if (!v) return NULL;
            PyTuple_SET_ITEM(axes, i, v);
        }
        if (PyDict_SetItemString(ans, "axes", axes) != 0) return NULL;
    }
    if (f->has_matrix) {
        RAII_PyObject(t, Py_BuildValue("(dddd)", f->matrix[0], f->matrix[1], f->matrix[2], f->matrix[3]));
        if (!t || PyDict_SetItemString(ans, "matrix", t) != 0) return NULL;
    }
    return Py_NewRef(ans);
}
// }}}

static PyMethodDef module_methods[] = {
    {"fc_list", (PyCFunction)(void (*)(void))(fc_list), METH_VARARGS | METH_KEYWORDS, NULL},
    METHODB(fc_match, METH_VARARGS),
    METHODB(fc_match_postscript_name, METH_VARARGS),
    METHODB(add_font_file, METH_VARARGS),
    METHODB(clear_fallback_font_cache, METH_NOARGS),
    {"fc_match_fallback", (PyCFunction)(void (*)(void))(fc_match_fallback), METH_VARARGS | METH_KEYWORDS, NULL},
    {NULL, NULL, 0, NULL} /* Sentinel */
};

bool
init_fontconfig_library(PyObject *module) {
    register_at_exit_cleanup_func(FONTCONFIG_CLEANUP_FUNC, finalize);
    if (PyModule_AddFunctions(module, module_methods) != 0) return false;
    PyModule_AddIntConstant(module, "FC_WEIGHT_REGULAR", DW_FC_WEIGHT_REGULAR);
    PyModule_AddIntConstant(module, "FC_WEIGHT_MEDIUM", DW_FC_WEIGHT_MEDIUM);
    PyModule_AddIntConstant(module, "FC_WEIGHT_SEMIBOLD", DW_FC_WEIGHT_SEMIBOLD);
    PyModule_AddIntConstant(module, "FC_WEIGHT_BOLD", DW_FC_WEIGHT_BOLD);
    PyModule_AddIntConstant(module, "FC_SLANT_ITALIC", DW_FC_SLANT_ITALIC);
    PyModule_AddIntConstant(module, "FC_SLANT_ROMAN", DW_FC_SLANT_ROMAN);
    PyModule_AddIntConstant(module, "FC_PROPORTIONAL", DW_FC_PROPORTIONAL);
    PyModule_AddIntConstant(module, "FC_DUAL", DW_FC_DUAL);
    PyModule_AddIntConstant(module, "FC_MONO", DW_FC_MONO);
    PyModule_AddIntConstant(module, "FC_CHARCELL", DW_FC_CHARCELL);
    PyModule_AddIntConstant(module, "FC_WIDTH_NORMAL", DW_FC_WIDTH_NORMAL);
    return true;
}
