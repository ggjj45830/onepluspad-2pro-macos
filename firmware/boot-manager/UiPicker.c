/* SPDX-License-Identifier: BSD-2-Clause-Patent */
/* Dark minimalist EN/ZH graphical boot picker renderer for UniXNU. */
#include "Internal.h"
#include "PickerLogic.h"
#include "BootHandoff.h"
#include "PickerAssets.h"
#include "PickerCanvas.h"
#include "PickerBmp.h"

#define RGB(r, g, b)  PCV_RGB (r, g, b)

enum { C_BG, C_IDLE, C_SEL, C_BDR, C_BDR_SEL, C_WELL, C_FG, C_MUTED, C_AMBER, C_OS_SEL, C_OS_BDR };
STATIC CONST pcv_u32  mPal[] = {
  RGB (0x0A, 0x0B, 0x0E), RGB (0x14, 0x16, 0x1B), RGB (0x20, 0x24, 0x2D),
  RGB (0x26, 0x2A, 0x33), RGB (0xE8, 0xEC, 0xF4), RGB (0x1B, 0x1E, 0x26),
  RGB (0xF2, 0xF4, 0xF8), RGB (0x8E, 0x94, 0xA0), RGB (0xF5, 0xB9, 0x71),
  RGB (0x1B, 0x28, 0x3D), RGB (0x9C, 0xBE, 0xFF),
};

/* Indexed by PICKER_OS_ICON. */
STATIC CONST pcv_u32  mOsColor[] = {
  RGB (0xA5, 0xD1, 0xFF), RGB (0xFF, 0x78, 0x46), RGB (0x82, 0xDA, 0xA4), RGB (0x8E, 0x94, 0xA0),
};

//
// With a background picture the chrome is drawn translucent over it; without
// one (no [ui] background, or the picture was rejected) every layer stays
// opaque, exactly the solid dark theme.
//
#define A_PHOTO_CARD   0x9CU
#define A_PHOTO_CARDS  0xB6U
#define A_PHOTO_EDGE   0x52U
#define A_PHOTO_WELL   0x5AU
#define A_PHOTO_BAND   0xA6U
#define A_PHOTO_SHADOW 0x86U

STATIC struct picker_layout           mLay;
STATIC BOOLEAN                        mActive;
STATIC BOOLEAN                        mHasBg;
STATIC UINT8                          mLang;
STATIC EFI_GRAPHICS_OUTPUT_PROTOCOL   *mGop;
STATIC pcv_u32                        *mBg;   /* background picture, mLay.w x mLay.h */
STATIC pcv_u32                        *mCv;   /* composed frame, mLay.w x mLay.h */
STATIC struct pcv_canvas              mBgF;
STATIC struct pcv_canvas              mCvF;

STATIC VOID Flush (UINTN X, UINTN Y, UINTN W, UINTN H)
{
  if (mGop == NULL || mCv == NULL || W == 0 || H == 0 || X >= mLay.w || Y >= mLay.h)
    return;
  if (W > mLay.w - X)
    W = mLay.w - X;
  if (H > mLay.h - Y)
    H = mLay.h - Y;
  mGop->Blt (mGop, (EFI_GRAPHICS_OUTPUT_BLT_PIXEL *)mCv, EfiBltBufferToVideo, X, Y, X, Y, W, H, mLay.w * sizeof (pcv_u32));
}

// Put the background back under a rectangle of the composed frame.
STATIC VOID Restore (UINTN X, UINTN Y, UINTN W, UINTN H)
{
  if (mCv == NULL)
    return;
  if (mHasBg && mBg != NULL)
    pcv_copy (&mCvF, &mBgF, (pcv_u32)X, (pcv_u32)Y, (pcv_u32)W, (pcv_u32)H);
  else
    pcv_fill (&mCvF, (pcv_u32)X, (pcv_u32)Y, (pcv_u32)W, (pcv_u32)H, mPal[C_BG], 255U);
}

STATIC VOID Paint (UINTN X, UINTN Y, UINTN W, UINTN H, pcv_u32 Rgb, UINT8 Alpha)
{
  pcv_fill (&mCvF, (pcv_u32)X, (pcv_u32)Y, (pcv_u32)W, (pcv_u32)H, Rgb, mHasBg ? (pcv_u32)Alpha : 255U);
}

STATIC VOID BlitRle (UINTN X, UINTN Y, UINTN W, UINTN H, CONST UINT8 *Rle, pcv_u32 Rgb, UINT8 Alpha)
{
  if (W == 0 || H == 0 || W * H > PICKER_OS_ICON_PX * PICKER_OS_ICON_PX)
    return;
  pcv_rle (&mCvF, (pcv_u32)X, (pcv_u32)Y, (pcv_u32)W, (pcv_u32)H, Rle, Rgb, Alpha);
}

STATIC VOID DrawRoundBox (UINTN X, UINTN Y, UINTN W, UINTN H,
                          pcv_u32 Fill, UINT8 FillA, pcv_u32 Bdr, UINT8 BdrA, BOOLEAN Border)
{
  CONST UINTN  R = PICKER_CORNER_R;
  Paint (X + R, Y, W - 2 * R, H, Fill, FillA);
  Paint (X, Y + R, W, H - 2 * R, Fill, FillA);
  if (Border) {
    Paint (X + R, Y, W - 2 * R, 2, Bdr, BdrA);
    Paint (X + R, Y + H - 2, W - 2 * R, 2, Bdr, BdrA);
    Paint (X, Y + R, 2, H - 2 * R, Bdr, BdrA);
    Paint (X + W - 2, Y + R, 2, H - 2 * R, Bdr, BdrA);
  }
  for (UINTN q = 0; q < 4; ++q) {
    UINTN  Cx = (q & 1) ? (X + W - R) : X;
    UINTN  Cy = (q & 2) ? (Y + H - R) : Y;
    for (UINTN dy = 0; dy < R; ++dy) {
      UINTN  my = (q & 2) ? (R - 1 - dy) : dy;
      for (UINTN dx = 0; dx < R; ++dx) {
        UINTN    mx   = (q & 1) ? (R - 1 - dx) : dx;
        UINT8    a    = gPickerCornerMask[my][mx];
        BOOLEAN  Edge = a > 0 && (mx < 2 || my < 2 ||
                        gPickerCornerMask[my - 2][mx] == 0 || gPickerCornerMask[my][mx - 2] == 0);
        UINT32   Base = Edge ? BdrA : FillA;
        UINT32   A    = mHasBg ? (Base * a / 3U) : ((UINT32)a * 85U);
        if (a > 0)
          pcv_px (&mCvF, (pcv_u32)(Cx + dx), (pcv_u32)(Cy + dy), Edge ? Bdr : Fill, A);
      }
    }
  }
}

STATIC CONST PICKER_GLYPH *FindGlyph (UINT16 Cp)
{
  UINTN  Lo = 0, Hi = PICKER_GLYPH_COUNT;
  while (Lo < Hi) {
    UINTN  Mid = Lo + (Hi - Lo) / 2;
    if (gPickerGlyphs[Mid].Cp == Cp)
      return &gPickerGlyphs[Mid];
    if (gPickerGlyphs[Mid].Cp < Cp)
      Lo = Mid + 1;
    else
      Hi = Mid;
  }
  return &gPickerGlyphs[0];
}

STATIC VOID DrawText (UINTN X, UINTN Y, UINTN MaxX, CONST CHAR16 *S, pcv_u32 Rgb, BOOLEAN Shadow)
{
  for (; S != NULL && *S != 0; ++S) {
    CONST PICKER_GLYPH  *G  = FindGlyph (*S);
    INTN                Gx  = (INTN)X + G->Dx, Gy = (INTN)Y + G->Dy;
    if (G->W > 0 && G->H > 0 && Gx >= 0 && Gy >= 0 &&
        (UINTN)Gx + G->W <= MaxX && (UINTN)Gy + G->H <= mLay.h)
    {
      if (Shadow && mHasBg && (UINTN)Gx + G->W + 2 <= MaxX && (UINTN)Gy + G->H + 2 <= mLay.h)
        BlitRle ((UINTN)Gx + 2, (UINTN)Gy + 2, G->W, G->H, &gPickerGlyphRle[G->Off], RGB (0, 0, 0),
                 A_PHOTO_SHADOW);
      BlitRle ((UINTN)Gx, (UINTN)Gy, G->W, G->H, &gPickerGlyphRle[G->Off], Rgb, 0xFFU);
    }
    X += G->Adv;
  }
}

STATIC VOID DrawBand (UINTN Y, CONST CHAR16 *S, pcv_u32 Rgb)
{
  Restore (0, Y, mLay.w, PICKER_FONT_HEIGHT + 8);
  Paint (0, Y, mLay.w, PICKER_FONT_HEIGHT + 8, mPal[C_BG], A_PHOTO_BAND);
  if (S != NULL && *S != 0) {
    UINTN  W = 0;
    for (CONST CHAR16 *p = S; *p != 0; ++p)
      W += FindGlyph (*p)->Adv;
    DrawText ((W < mLay.w) ? (mLay.w - W) / 2 : 0, Y + 4, mLay.w, S, Rgb, TRUE);
  }
  Flush (0, Y, mLay.w, PICKER_FONT_HEIGHT + 8);
}

STATIC CONST CHAR16 *TrNotice (CONST CHAR16 *N)
{
  if (mLang != 0 && N != NULL)
    for (UINTN i = 0; i < PICKER_NOTICE_COUNT; ++i)
      if (StrCmp (N, gPickerNotices[i].En) == 0)
        return gPickerNotices[i].Zh;
  return N;
}

STATIC VOID DrawBanner (IN UNIXNU_UI *Ui, IN CONST UNIXNU_CONFIG *Config)
{
  CHAR16        Buf[160];
  CONST CHAR16  *Msg = NULL;

  if (Ui->Notice[0] != 0)
    Msg = TrNotice (Ui->Notice);
  else if (Config->Error[0] != 0 || Config->Notice[0] != 0) {
    UnicodeSPrintAsciiFormat (Buf, sizeof (Buf), "%a", (Config->Error[0] != 0) ? Config->Error : Config->Notice);
    Msg = (Config->Error[0] != 0) ? Buf : TrNotice (Buf);
  }
  DrawBand (mLay.notice_y, Msg, mPal[C_AMBER]);
}

STATIC BOOLEAN IsUtil (CONST UNIXNU_ENTRY *E)
{
  return E->Type == UniXNUEntryAction && (E->Action == UniXNUActionReset ||
         E->Action == UniXNUActionShutdown || E->Action == UniXNUActionFastboot);
}

STATIC CONST CHAR16 *SlotLabel (CONST UNIXNU_CONFIG *Cfg, UINTN Idx, UINTN *IconOut)
{
  if (Idx == mLay.lang_slot) {
    *IconOut = PickerUIconLang;
    return gPickerStr[mLang][PICKER_STR_LANG_LABEL];
  }
  CONST UNIXNU_ENTRY  *E = &Cfg->Entries[Idx];
  if (E->Id != NULL && AsciiStriCmp (E->Id, BOOT_INSTALLER_ENTRY) == 0) {
    *IconOut = PickerIconGeneric;
    return gPickerStr[mLang][PICKER_STR_ENTRY_INSTALLER];
  }
  if (IsUtil (E)) {
    *IconOut = (E->Action == UniXNUActionReset) ? PickerUIconReset :
               (E->Action == UniXNUActionShutdown) ? PickerUIconShutdown : PickerUIconFastboot;
    return gPickerStr[mLang][PICKER_STR_ACT_RESET + *IconOut];
  }
  *IconOut = (E->Id == NULL) ? PickerIconGeneric :
             (AsciiStriCmp (E->Id, "macos") == 0) ? PickerIconMacos :
             (AsciiStriCmp (E->Id, "linux") == 0) ? PickerIconLinux :
             (AsciiStriCmp (E->Id, "android") == 0) ? PickerIconAndroid : PickerIconGeneric;
  return (E->Title != NULL) ? E->Title : L"OS";
}

// Decode [ui] background into mBg; on any failure mBg stays black and mHasBg FALSE.
STATIC VOID LoadBackground (IN UNIXNU_CONFIG *Config)
{
  VOID        *Raw    = NULL;
  UINTN       Size    = 0;
  EFI_STATUS  Status;
  int         Rc;

  mHasBg = FALSE;
  pcv_fill (&mBgF, 0, 0, mLay.w, mLay.h, mPal[C_BG], 255U);
  if (Config->Background == NULL || Config->Volume == NULL)
    return;
  Status = UniXNUReadFile (Config->Volume, Config->Background, &Raw, &Size);
  if (EFI_ERROR (Status) || Raw == NULL || Size == 0) {
    UniXNULog ("bg: %s: unreadable, black background", Config->Background);
    return;
  }
  Rc = picker_bmp_decode ((CONST pcv_u8 *)Raw, (pcv_u32)Size, &mBgF);
  if (Rc != PICKER_BMP_OK) {
    UniXNULog ("bg: %s: %a, black background", Config->Background, picker_bmp_error (Rc));
    pcv_fill (&mBgF, 0, 0, mLay.w, mLay.h, mPal[C_BG], 255U);
  } else {
    mHasBg = TRUE;
    UniXNULog ("bg: %s: %ux%u picture", Config->Background, mLay.w, mLay.h);
  }
  FreePool (Raw);
}

VOID UniXNUUiPickerInit (IN UNIXNU_CONFIG *Config, OUT UNIXNU_UI *Ui)
{
  mActive = FALSE;
  mHasBg  = FALSE;
  mGop    = NULL;
  mLang   = (Config->Lang != 0) ? 1 : 0;
  if (Ui->Mode != UniXNUUiGraphics || Ui->Gop == NULL || Ui->Portrait)
    return;
  pkr_u32  Mask = 0U;
  for (UINTN i = 0; i < Config->EntryCount && i < PICKER_MAX_SLOTS; ++i) {
    if (Config->Entries[i].Type == UniXNUEntryAction &&
        (Config->Entries[i].Action == UniXNUActionTools || Config->Entries[i].Action == UniXNUActionExit))
      return;
    if (IsUtil (&Config->Entries[i]))
      Mask |= (1U << i);
  }
  if (picker_compute_layout (Ui->Width, Ui->Height, (pkr_u32)Config->EntryCount, Mask, &mLay) != 0) {
    UINTN  Bytes = (UINTN)mLay.w * mLay.h * sizeof (pcv_u32);
    if (mBg != NULL) {
      FreePool (mBg);
      mBg = NULL;
    }
    if (mCv != NULL) {
      FreePool (mCv);
      mCv = NULL;
    }
    mBg = AllocatePool (Bytes);
    mCv = AllocatePool (Bytes);
    if (mBg == NULL || mCv == NULL) {
      if (mBg != NULL) {
        FreePool (mBg);
      }
      if (mCv != NULL) {
        FreePool (mCv);
      }
      mBg = NULL;
      mCv = NULL;
      return;   // no canvas: Ui.c falls back to the text-oriented default theme
    }
    mBgF.px = mBg;
    mBgF.w  = mLay.w;
    mBgF.h  = mLay.h;
    mCvF.px = mCv;
    mCvF.w  = mLay.w;
    mCvF.h  = mLay.h;
    mGop    = Ui->Gop;
    LoadBackground (Config);
    mActive         = TRUE;
    Ui->VisibleRows = mLay.count;
  }
}

BOOLEAN UniXNUUiPickerIsActive (IN CONST UNIXNU_UI *Ui)
{
  return mActive && Ui != NULL && Ui->Mode == UniXNUUiGraphics && Ui->Theme == UniXNUThemePicker;
}

VOID UniXNUUiPickerDrawEntry (IN UNIXNU_UI *Ui, IN UNIXNU_CONFIG *Config, IN UINTN Index, IN BOOLEAN Selected)
{
  if (!UniXNUUiPickerIsActive (Ui) || Index >= mLay.count)
    return;
  CONST struct picker_slot  *S    = &mLay.slots[Index];
  UINTN                     Icon  = 0;
  CONST CHAR16              *Lbl  = SlotLabel (Config, Index, &Icon);
  pcv_u32                   Fill  = mPal[Selected ? C_SEL : C_IDLE];
  UINT8                     FillA = Selected ? A_PHOTO_CARDS : A_PHOTO_CARD;
  pcv_u32                   Bdr   = Selected ? mPal[C_BDR_SEL] : (mHasBg ? mPal[C_FG] : mPal[C_BDR]);
  UINT8                     BdrA  = Selected ? 0xFFU : (mHasBg ? A_PHOTO_EDGE : 0xFFU);
  pcv_u32                   Fg    = mPal[Selected ? C_FG : C_MUTED];
  UINTN                     Tw    = 0;
  for (CONST CHAR16 *p = Lbl; p != NULL && *p != 0; ++p)
    Tw += FindGlyph (*p)->Adv;

  if (S->kind == PICKER_SLOT_OS && Selected) {
    Fill  = mPal[C_OS_SEL];
    Bdr   = mPal[C_OS_BDR];
    FillA = mHasBg ? 0xD8U : 0xFFU;
    BdrA  = 0xFFU;
  }
  Restore (S->x, S->y, S->w, S->h);
  DrawRoundBox (S->x, S->y, S->w, S->h, Fill, FillA, Bdr, BdrA, TRUE);
  if (S->kind == PICKER_SLOT_OS) {
    UINTN  Wsz = (S->h >= 400U) ? 220U : 176U;
    UINTN  Wx  = S->x + (S->w - Wsz) / 2, Wy = S->y + (S->h - Wsz) / 4;
    UINTN  Ty  = Wy + Wsz + ((S->h > Wsz + PICKER_FONT_HEIGHT) ? (S->h - Wsz - PICKER_FONT_HEIGHT) / 3 : 8);
    DrawRoundBox (Wx, Wy, Wsz, Wsz, mPal[C_WELL], A_PHOTO_WELL, mPal[C_WELL], A_PHOTO_WELL, FALSE);
    BlitRle (Wx + (Wsz - PICKER_OS_ICON_PX) / 2, Wy + (Wsz - PICKER_OS_ICON_PX) / 2,
             PICKER_OS_ICON_PX, PICKER_OS_ICON_PX, &gPickerIconRle[gPickerOsIconOff[Icon]], mOsColor[Icon], 0xFFU);
    DrawText (S->x + ((Tw < S->w) ? (S->w - Tw) / 2 : 0), Ty, S->x + S->w, Lbl, Fg, FALSE);
  } else {
    UINTN  Tot = PICKER_UT_ICON_PX + 16 + Tw, Sx = S->x + ((Tot < S->w) ? (S->w - Tot) / 2 : 12);
    UINTN  Ty  = S->y + ((S->h > PICKER_FONT_HEIGHT) ? (S->h - PICKER_FONT_HEIGHT) / 2 : 0);
    BlitRle (Sx, S->y + (S->h - PICKER_UT_ICON_PX) / 2, PICKER_UT_ICON_PX, PICKER_UT_ICON_PX,
             &gPickerIconRle[gPickerUtilIconOff[Icon]], Fg, 0xFFU);
    DrawText (Sx + PICKER_UT_ICON_PX + 16, Ty, S->x + S->w - 8, Lbl, Fg, FALSE);
  }
  Flush (S->x, S->y, S->w, S->h);
}

VOID UniXNUUiPickerDrawFrame (IN UNIXNU_UI *Ui, IN UNIXNU_CONFIG *Config)
{
  if (!UniXNUUiPickerIsActive (Ui))
    return;
  Restore (0, 0, mLay.w, mLay.h);
  Flush (0, 0, mLay.w, mLay.h);
  CONST CHAR16  *Author = gPickerStr[0][PICKER_STR_AUTHOR];
  UINTN         Aw      = 0;
  for (CONST CHAR16 *p = Author; *p != 0; ++p)
    Aw += FindGlyph (*p)->Adv;
  DrawText (72, (mLay.top_h - PICKER_FONT_HEIGHT) / 2, mLay.w - 72 - Aw - 48, Config->Title, mPal[C_FG], TRUE);
  DrawText (mLay.w - 72 - Aw, (mLay.top_h - PICKER_FONT_HEIGHT) / 2, mLay.w - 72, Author, mPal[C_MUTED], TRUE);
  Paint (0, mLay.top_h - 1, mLay.w, 1, mHasBg ? mPal[C_FG] : mPal[C_BDR], 0x40U);
  Flush (0, 0, mLay.w, mLay.top_h);
  DrawBanner (Ui, Config);
}

VOID UniXNUUiPickerDrawStatus (IN UNIXNU_UI *Ui, IN UINTN Line, IN CONST CHAR16 *Text)
{
  if (!UniXNUUiPickerIsActive (Ui) || Line > 2)
    return;
  UINTN  Y[3] = { mLay.status_y, mLay.hint_y, mLay.notice_y };
  UINT8  C[3] = { C_FG, C_MUTED, C_AMBER };
  DrawBand (Y[Line], (Line == 2) ? TrNotice (Text) : Text, mPal[C[Line]]);
}

VOID UniXNUUiPickerToggleLang (IN UNIXNU_UI *Ui, IN UNIXNU_CONFIG *Config, IN UINTN Selected)
{
  mLang ^= 1U;
  if (!UniXNUUiPickerIsActive (Ui))
    return;
  DrawBanner (Ui, Config);
  for (UINTN i = 0; i < mLay.count; ++i)
    if (mLay.slots[i].kind != PICKER_SLOT_OS)
      UniXNUUiPickerDrawEntry (Ui, Config, i, i == Selected);
}

VOID UniXNUUiPickerDrawCountdown (IN UNIXNU_UI *Ui, IN CONST UNIXNU_CONFIG *Config, IN UINTN TargetIdx,
                                  IN BOOLEAN Terminal, IN BOOLEAN HasInput, IN INTN RemMs)
{
  CHAR16  Buf[128];
  UINTN   IdleSec = (Config->FallbackTimeout > 0) ? Config->FallbackTimeout : 1;

  if (RemMs < 0) {
    UnicodeSPrint (Buf, sizeof (Buf), L"%s", gPickerStr[mLang][PICKER_STR_SELECT_OS]);
  } else {
    UINT32  S = (UINT32)((RemMs + 999) / 1000);
    if (Terminal)
      UnicodeSPrint (Buf, sizeof (Buf), L"%s%u%s", gPickerStr[mLang][PICKER_STR_RECOV_PRE],
                     S, gPickerStr[mLang][PICKER_STR_RECOV_SUF]);
    else if (mLang == 0)
      UnicodeSPrint (Buf, sizeof (Buf), L"%s%s%s%u%s", gPickerStr[0][PICKER_STR_BOOT_PRE],
                     Config->Entries[TargetIdx].Title, gPickerStr[0][PICKER_STR_BOOT_MID],
                     S, gPickerStr[0][PICKER_STR_BOOT_SUF]);
    else
      UnicodeSPrint (Buf, sizeof (Buf), L"%u%s%s", S, gPickerStr[1][PICKER_STR_BOOT_MID],
                     Config->Entries[TargetIdx].Title);
  }
  DrawBand (mLay.status_y, Buf, mPal[C_FG]);
  if (!HasInput || RemMs >= 0) {
    CONST CHAR16  *H = gPickerStr[mLang][!HasInput ? PICKER_STR_HINT_NO_INPUT : PICKER_STR_HINT_TIMER];
    DrawBand (mLay.hint_y, H, mPal[C_MUTED]);
  } else {
    UnicodeSPrint (Buf, sizeof (Buf), gPickerStr[mLang][PICKER_STR_HINT_PAUSED], (UINT32)IdleSec);
    DrawBand (mLay.hint_y, Buf, mPal[C_MUTED]);
  }
}

INTN UniXNUUiPickerHitTest (IN UINT32 X, IN UINT32 Y)
{ return mActive ? (INTN)picker_hit_test (&mLay, X, Y) : -1; }

CONST CHAR16 *UniXNUUiPickerCancelStr (VOID)
{ return gPickerStr[mLang][PICKER_STR_CANCEL]; }
