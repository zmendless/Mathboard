// Text: fontconfig picks the font (system-ui, else sans-serif, at weights 400 and 600), FreeType draws it.
#include "text.h"
#include <fontconfig/fontconfig.h>
#include <ft2build.h>
#include FT_FREETYPE_H
#include FT_SYNTHESIS_H
#include <math.h>
#include <stdio.h>

static FT_Library lib;
static FT_Face faces[2]; // regular, semibold
static int embolden[2];

static int open_face(int bold, char *about, int n) {
  FcPattern *pat = FcNameParse((const FcChar8 *)"system-ui,sans-serif");
  if (!pat) return 0;
  FcPatternAddInteger(pat, FC_WEIGHT, bold ? FC_WEIGHT_SEMIBOLD : FC_WEIGHT_REGULAR);
  FcConfigSubstitute(NULL, pat, FcMatchPattern);
  FcDefaultSubstitute(pat);
  FcResult res;
  FcPattern *match = FcFontMatch(NULL, pat, &res);
  FcPatternDestroy(pat);
  if (!match) return 0;
  FcChar8 *file = NULL;
  int index = 0, ok = 0;
  FcBool emb = FcFalse;
  if (FcPatternGetString(match, FC_FILE, 0, &file) == FcResultMatch) {
    FcPatternGetInteger(match, FC_INDEX, 0, &index);
    FcPatternGetBool(match, FC_EMBOLDEN, 0, &emb);
    ok = FT_New_Face(lib, (const char *)file, index, &faces[bold]) == 0;
    embolden[bold] = emb == FcTrue;
    if (ok && !bold) snprintf(about, n, "%s", (const char *)file);
  }
  FcPatternDestroy(match);
  return ok;
}

int text_init(char *about, int n) {
  snprintf(about, n, "none found");
  if (FT_Init_FreeType(&lib) || !FcInit()) return 0;
  if (!open_face(0, about, n)) return 0;
  if (!open_face(1, about, n)) { faces[1] = faces[0]; embolden[1] = 1; }
  return 1;
}

// The next character of UTF-8 text.
static unsigned next_char(const char **sp) {
  const unsigned char *s = (const unsigned char *)*sp;
  unsigned c = *s++;
  int more = c >= 0xf0 ? 3 : c >= 0xe0 ? 2 : c >= 0xc0 ? 1 : 0;
  if (more) c &= 0x3f >> more;
  while (more-- && (*s & 0xc0) == 0x80) c = c << 6 | (*s++ & 0x3f);
  *sp = (const char *)s;
  return c;
}

float text_draw(Cover *m, const char *s, float x, float y, float line_h, float px, int bold, Rect clip) {
  FT_Face f = faces[bold ? 1 : 0];
  if (!f) return 0;
  FT_Set_Char_Size(f, 0, (FT_F26Dot6)lroundf(px * 64), 72, 72);
  double asc = f->size->metrics.ascender / 64.0, desc = -f->size->metrics.descender / 64.0;
  double base = y + (line_h - (asc + desc)) / 2 + asc, pen = x;
  FT_UInt prev = 0;
  int kern = FT_HAS_KERNING(f);
  while (*s) {
    FT_UInt gi = FT_Get_Char_Index(f, next_char(&s));
    if (kern && prev && gi) { FT_Vector k; if (!FT_Get_Kerning(f, prev, gi, FT_KERNING_DEFAULT, &k)) pen += k.x / 64.0; }
    prev = gi;
    if (FT_Load_Glyph(f, gi, FT_LOAD_TARGET_LIGHT)) continue;
    if (bold && embolden[1]) FT_GlyphSlot_Embolden(f->glyph);
    if (m) {
      if (FT_Render_Glyph(f->glyph, FT_RENDER_MODE_NORMAL)) continue;
      FT_Bitmap *b = &f->glyph->bitmap;
      int gx = (int)lround(pen) + f->glyph->bitmap_left, gy = (int)lround(base) - f->glyph->bitmap_top;
      Rect r = rect_meet(rect_meet((Rect){ gx, gy, gx + (int)b->width, gy + (int)b->rows }, clip), (Rect){ 0, 0, m->w, m->h });
      for (int yy = r.y0; yy < r.y1; yy++) for (int xx = r.x0; xx < r.x1; xx++) {
        uint8_t v = b->buffer[(yy - gy) * b->pitch + (xx - gx)], *p = m->px + (size_t)yy * m->w + xx;
        if (v > *p) *p = v;
      }
    }
    pen += f->glyph->advance.x / 64.0;
  }
  return (float)(pen - x);
}
