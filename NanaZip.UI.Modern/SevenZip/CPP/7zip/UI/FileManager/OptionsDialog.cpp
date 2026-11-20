// OptionsDialog.cpp

#include "StdAfx.h"

#include "../../../Windows/Control/Dialog.h"
#include "../../../Windows/Control/PropertyPage.h"

#include "DialogSize.h"

#include "EditPage.h"
#include "EditPageRes.h"
#include "FoldersPage.h"
#include "FoldersPageRes.h"
#include "MenuPage.h"
#include "MenuPageRes.h"
#include "SettingsPage.h"
#include "SettingsPageRes.h"

#include "App.h"
#include "LangUtils.h"

#include "resource.h"

using namespace NWindows;

// **************** NanaZip Modification Start ****************
#include <NanaZip.Modern.h>

extern HINSTANCE g_hInstance;

// The compact template keeps the same controls in two 116-DLU columns, so
// it is usable only when no localized label exceeds one column. A label that
// fell back to English uses the template text and always fits, so only the
// candidates that carry a real non-English translation need measuring.
static bool IsEnglishFallback(const wchar_t *language)
{
  return !language || !*language
      || ((language[0] == L'e' || language[0] == L'E')
          && (language[1] == L'n' || language[1] == L'N')
          && (language[2] == L'\0' || language[2] == L'-'));
}

static bool SettingsCompactLayoutFits()
{
  static const UINT kLabelIDs[] = {
      IDX_SETTINGS_SHOW_DOTS,
      IDX_SETTINGS_SHOW_REAL_FILE_ICONS,
      IDX_SETTINGS_SHOW_SYSTEM_MENU,
      IDX_SETTINGS_FULL_ROW,
      IDX_SETTINGS_SHOW_GRID,
      IDX_SETTINGS_SINGLE_CLICK,
      IDX_SETTINGS_ALTERNATIVE_SELECTION,
      IDX_SETTINGS_LARGE_PAGES,
      IDX_SETTINGS_WANT_ARC_HISTORY,
      IDX_SETTINGS_WANT_PATH_HISTORY,
      IDX_SETTINGS_WANT_COPY_HISTORY,
      IDX_SETTINGS_WANT_FOLDER_HISTORY,
      IDX_SETTINGS_SHOW_FILE_SIZE_UNITS,
      IDX_SETTINGS_LOWERCASE_HASHES,
      IDX_SETTINGS_VAULT_ENABLED
  };

  const HWND window = ::CreateWindowExW(
      0, L"Button", NULL, BS_AUTOCHECKBOX, 0, 0, 0, 0, NULL, NULL,
      g_hInstance, NULL);
  if (!window)
    return false;

  // Match the dialog template's 8-point font at the current DPI. A fixed
  // pixel height measures too small when the display is scaled above 100%.
  const HDC screenDC = ::GetDC(NULL);
  int fontHeight = -11;
  if (screenDC)
  {
    fontHeight = -::MulDiv(8, ::GetDeviceCaps(screenDC, LOGPIXELSY), 72);
    ::ReleaseDC(NULL, screenDC);
  }

  const HFONT font = ::CreateFontW(
      fontHeight, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
      OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
      DEFAULT_PITCH | FF_DONTCARE, L"MS Shell Dlg");
  if (font)
    ::SendMessageW(window, WM_SETFONT, (WPARAM)font, FALSE);

  // The dialog template uses the system font, so its base unit must come from
  // GetDialogBaseUnits. A bare check box reports a much smaller metric here.
  const int baseUnitsX = LOWORD(::GetDialogBaseUnits());

  // One dialog unit is a quarter of the average character width.
  const int budgetX = 116 * baseUnitsX / 4;

  bool fits = true;
  for (unsigned i = 0; i < ARRAY_SIZE(kLabelIDs) && fits; i++)
  {
    const wchar_t *language =
        ::K7ModernGetLegacyStringResourceLanguage(kLabelIDs[i]);
    if (!language)
    {
      fits = false;
      break;
    }
    if (IsEnglishFallback(language))
    {
      continue;
    }

    const wchar_t *s = ::K7ModernGetLegacyStringResource(kLabelIDs[i]);
    if (!s)
    {
      fits = false;
      break;
    }
    ::SetWindowTextW(window, s);
    SIZE size = { 0, 0 };
    if (!::SendMessageW(window, BCM_GETIDEALSIZE, 0, (LPARAM)&size)
        || size.cx > budgetX)
    {
      fits = false;
      break;
    }
  }

  if (font)
    ::DeleteObject(font);
  ::DestroyWindow(window);
  return fits;
}
// **************** NanaZip Modification End ****************

void OptionsDialog(HWND hwndOwner, HINSTANCE hInstance);
void OptionsDialog(HWND hwndOwner, HINSTANCE /* hInstance */)
{
  CMenuPage menuPage;
  CFoldersPage foldersPage;
  CEditPage editPage;
  CSettingsPage settingsPage;

  CObjectVector<NControl::CPageInfo> pages;
  BIG_DIALOG_SIZE(200, 200);

  const UINT pageIDs[] = {
      SIZED_DIALOG(IDD_MENU),
      SIZED_DIALOG(IDD_FOLDERS),
      SIZED_DIALOG(IDD_EDIT),
      // **************** NanaZip Modification Start ****************
      // The compact template keeps the same controls in two 116-DLU columns
      // and is used only when every label of the current language fits one.
      SettingsCompactLayoutFits() ? IDD_SETTINGS_COMPACT : IDD_SETTINGS
      // **************** NanaZip Modification End ****************
  };

  NControl::CPropertyPage *pagePointers[] = { &menuPage, &foldersPage, &editPage, &settingsPage };

  for (unsigned i = 0; i < ARRAY_SIZE(pageIDs); i++)
  {
    NControl::CPageInfo &page = pages.AddNew();
    page.ID = pageIDs[i];
    // **************** NanaZip Modification Start ****************
    // The compact settings template has no title resource of its own, so
    // the title is looked up with IDD_SETTINGS.
    LangString_OnlyFromLangFile(
        page.ID == IDD_SETTINGS_COMPACT ? IDD_SETTINGS : page.ID,
        page.Title);
    // **************** NanaZip Modification End ****************
    page.Page = pagePointers[i];
  }

  INT_PTR res = NControl::MyPropertySheet(pages, hwndOwner, LangString(IDS_OPTIONS));

  if (res != -1 && res != 0)
  {
    g_App.SetListSettings();
    g_App.RefreshAllPanels();
    // ::PostMessage(hwndOwner, kLangWasChangedMessage, 0 , 0);
  }
}
