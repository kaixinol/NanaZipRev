/*
 * PROJECT:    NanaZip.Modern
 * FILE:       NanaZip.Modern.h
 * PURPOSE:    Definition for NanaZip Modern Experience
 *
 * LICENSE:    The MIT License
 *
 * MAINTAINER: MouriNaruto (Kenji.Mouri@outlook.com)
 */

#ifndef NANAZIP_MODERN_EXPERIENCE
#define NANAZIP_MODERN_EXPERIENCE

#include <Windows.h>
#include <CommCtrl.h>

/**
 * @brief Get legacy string resource from NanaZip Modern Experience resources.
 * @param ResourceId The legacy string resource ID.
 * @return If the legacy string resource is found, it returns the pointer to the
 *         string. Otherwise, it returns nullptr.
 * @remark This function can be used without calling K7ModernInitialize.
 */
EXTERN_C LPCWSTR WINAPI K7ModernGetLegacyStringResource(
    _In_ UINT32 ResourceId);

/**
 * @brief Get the language qualifier of the candidate that
 *        K7ModernGetLegacyStringResource would currently return.
 * @param ResourceId The legacy string resource ID.
 * @return The BCP-47 language tag of the resolved candidate, or an empty
 *         string when the candidate is language neutral. Returns nullptr if
 *         the resource does not exist.
 * @remark Use this to tell a genuine translation from a language fallback.
 */
EXTERN_C LPCWSTR WINAPI K7ModernGetLegacyStringResourceLanguage(
    _In_ UINT32 ResourceId);

/**
 * @brief Get the BCP-47 language tag of the specified language which NanaZip
 *        Modern Experience provides.
 * @param Index The index of the language. The index 0 means following the
 *              system language settings.
 * @return If the language exists, it returns the pointer to the language tag,
 *         which is empty for the index 0. Otherwise, it returns nullptr.
 */
EXTERN_C LPCWSTR WINAPI K7ModernGetLanguageTag(
    _In_ UINT32 Index);

/**
 * @brief Get the name of the specified language which NanaZip Modern
 *        Experience provides, in that language.
 * @param Index The index of the language. The index 0 means following the
 *              system language settings.
 * @return If the language exists, it returns the pointer to the language name.
 *         Otherwise, it returns nullptr.
 */
EXTERN_C LPCWSTR WINAPI K7ModernGetLanguageName(
    _In_ UINT32 Index);

/**
 * @brief Override the language for NanaZip Modern Experience resources.
 * @param LanguageTag The BCP-47 language tag which you want to use. If this
 *                    parameter is nullptr or an empty string, the system
 *                    language settings will be used.
 * @return If the function succeeds, it returns S_OK. Otherwise, it returns an
 *         HRESULT error code.
 * @remark This function only affects the resources which are acquired after
 *         calling it, so you need to recreate the windows and the dialogs
 *         which are created by NanaZip Modern Experience for applying the new
 *         language.
 */
EXTERN_C HRESULT WINAPI K7ModernSetLanguageOverride(
    _In_opt_ LPCWSTR LanguageTag);

/**
 * @brief Apply the current theme to the XAML islands which NanaZip Modern
 *        Experience hosts in this process.
 * @param WindowHandle The handle to the window which hosts the XAML island.
 * @return If the function succeeds, it returns S_OK. Otherwise, it returns an
 *         HRESULT error code.
 * @remark The global Application.RequestedTheme cannot be changed after any
 *         XAML content exists, so every island has to be told its own
 *         RequestedTheme, and a newly created island starts with the default
 *         theme again. Call this after creating an island and whenever the
 *         theme of the process changes.
 */
EXTERN_C HRESULT WINAPI K7ModernRefreshTheme(
    _In_opt_ HWND WindowHandle);

/**
 * @brief Check whether NanaZip Modern Experience is available.
 * @return If NanaZip Modern Experience is available, it returns TRUE.
 *         Otherwise, it returns FALSE.
 */
EXTERN_C BOOL WINAPI K7ModernAvailable();

/**
 * @brief Initialize NanaZip Modern Experience.
 * @return If the function succeeds, it returns S_OK. Otherwise, it returns an
 *         HRESULT error code.
 */
EXTERN_C HRESULT WINAPI K7ModernInitialize();

/**
 * @brief Uninitialize NanaZip Modern Experience.
 * @return If the function succeeds, it returns S_OK. Otherwise, it returns an
 *         HRESULT error code.
 */
EXTERN_C HRESULT WINAPI K7ModernUninitialize();

/**
 * @brief Show the "Sponsor NanaZip" dialog.
 * @param ParentWindowHandle A handle to the owner window of the dialog to be
 *                           created. If this parameter is nullptr, the dialog
 *                           has no owner window.
 * @return The message loop exit code of the dialog.
 */
EXTERN_C INT WINAPI K7ModernShowSponsorDialog(
    _In_opt_ HWND ParentWindowHandle);

/**
 * @brief Show the "About NanaZip" dialog.
 * @param ParentWindowHandle A handle to the owner window of the dialog to be
 *                           created. If this parameter is nullptr, the dialog
 *                           has no owner window.
 * @param ExtendedMessage The extended message to be displayed. If this
 *                        parameter is nullptr, the extended message is empty.
 * @return The message loop exit code of the dialog.
 */
EXTERN_C INT WINAPI K7ModernShowAboutDialog(
    _In_opt_ HWND ParentWindowHandle,
    _In_opt_ LPCWSTR ExtendedMessage);

/**
 * @brief Show an information dialog with the specified title and content.
 * @param ParentWindowHandle A handle to the owner window of the dialog to be
 *                           created. If this parameter is nullptr, the dialog
 *                           has no owner window.
 * @param Title The title of the information dialog. If this parameter is
 *              nullptr, the title is empty.
 * @param Content The content of the information dialog. If this parameter is
 *                nullptr, the content is empty.
 * @return The message loop exit code of the dialog.
 */
EXTERN_C INT WINAPI K7ModernShowInformationDialog(
    _In_opt_ HWND ParentWindowHandle,
    _In_opt_ LPCWSTR Title,
    _In_opt_ LPCWSTR Content);

/**
 * @brief The progress window status structure.
 */
typedef struct _K7_PROGRESS_WINDOW_STATUS
{
    /**
     * @brief If true, the progress is shown in bytes. If false, the progress is
     *        shown in files.
     */
    BOOLEAN BytesProgressMode;

    /**
     * @brief If true, the operation is compression. If false, the operation is
     *        extraction.
     */
    BOOLEAN CompressionMode;

    /**
     * @brief If true, there is an error. If false, there is no error.
     */
    BOOLEAN HaveError;

    /**
     * @brief The title of the progress window.
     */
    LPCWSTR Title;

    /**
     * @brief The current file path being processed.
     */
    LPCWSTR FilePath;

    /**
     * @brief The total size of the operation in bytes. If unknown, it is set to
     *        static_cast<UINT64>(-1).
     */
    UINT64 TotalSize;

    /**
     * @brief The processed size of the operation in bytes.
     */
    UINT64 ProcessedSize;

    /**
     * @brief The number of total files. If unknown, it is set to
     *        static_cast<UINT64>(-1).
     */
    UINT64 TotalFiles;

    /**
     * @brief The number of processed files.
     */
    UINT64 ProcessedFiles;

    /**
     * @brief The input size in bytes. For compression, it is the original size.
     *        For extraction, it is the compressed size. If unknown, it is set
     *        to static_cast<UINT64>(-1).
     */
    UINT64 InputSize;

    /**
     * @brief The output size in bytes. For compression, it is the compressed
     *        size. For extraction, it is the original size. If unknown, it is
     *        set to static_cast<UINT64>(-1).
     */
    UINT64 OutputSize;

    /**
     * @brief The status message.
     */
    LPCWSTR Status;
} K7_PROGRESS_WINDOW_STATUS, *PK7_PROGRESS_WINDOW_STATUS;

/**
 * @brief Update the progress window status.
 * @param WindowHandle A handle to the progress window which acquired from the
 *                     window subclass procedure.
 * @param Status The progress window status to be updated.
 * @remark You must call this function only in the window subclass procedure of
 *         the progress window.
 */
EXTERN_C VOID WINAPI K7ModernUpdateProgressWindowStatus(
    _In_ HWND WindowHandle,
    _In_ PK7_PROGRESS_WINDOW_STATUS Status);

/**
 * @brief The WM_COMMAND BN_CLICKED ID for the "Pause" button will be sent to
 *        the progress window when the "Pause" button is clicked.
 */
#define K7_PROGRESS_WINDOW_COMMAND_PAUSE 446

/**
 * @brief Set the paused mode of the progress window.
 * @param WindowHandle A handle to the progress window which acquired from the
 *                     window subclass procedure.
 * @param Paused If true, the UI of the progress window will be updated to the
 *               paused mode. If false, the UI of the progress window will be
 *               updated to the normal mode.
 * @remark You must call this function only in the window subclass procedure of
 *         the progress window.
 */
EXTERN_C VOID WINAPI K7ModernSetProgressWindowPausedMode(
    _In_ HWND WindowHandle,
    _In_ BOOL Paused);

/**
 * @brief Show the progress window.
 * @param ParentWindowHandle A handle to the owner window of the dialog to be
 *                           created. If this parameter is nullptr, the dialog
 *                           has no owner window.
 * @param Title The title of the progress window. If this parameter is
 *              nullptr, the title is empty.
 * @param ShowCompressionInformation If true, the progress window will show
 *                                   the packed size and compression ratio.
 *                                   Otherwise, the packed size and compression
 *                                   ratio will be hidden.
 * @param WindowSubclassHandler The window subclass procedure for the progress
 *                              window.
 * @param WindowSubclassContext The context pointer for the window subclass
 *                              procedure.
 * @return The message loop exit code of the dialog.
 */
EXTERN_C INT WINAPI K7ModernShowProgressWindow(
    _In_opt_ HWND ParentWindowHandle,
    _In_opt_ LPCWSTR Title,
    _In_ BOOL ShowCompressionInformation,
    _In_ SUBCLASSPROC WindowSubclassHandler,
    _In_ LPVOID WindowSubclassContext);

/**
 * @brief The WM_COMMAND BN_CLICKED ID for the "OK" button will be sent to
 *        the copy location dialog when the "OK" button is clicked.
 */
#define K7_COPY_LOCATION_DIALOG_RESULT_OK 1
#define K7_COPY_LOCATION_DIALOG_RESULT_EXTRACT_ALL 2

/**
 * @brief Show the copy location dialog window.
 * @param ParentWindowHandle A handle to the owner window of the dialog to be
 *                           created. If this parameter is nullptr, the dialog
 *                           has no owner window.
 * @param Title The title of the copy location dialog window.
                If this parameter is nullptr, the title is empty.
 * @param Subtitle The subtitle of the copy location dialog window.
                   If this parameter is nullptr, the subtitle is empty.
 * @param AdditionalInformation The additional information text of
 *                              the copy location dialog window.
 *                              If this parameter is nullptr, the additional
                                information text is empty.
 * @param InitialPath The initial path set on the copy location dialog.
 * @param WindowSubclassHandler The window subclass procedure for the progress
 *                              window.
 * @param WindowSubclassContext The context pointer for the window subclass
 *                              procedure.
 * @return The message loop exit code of the dialog.
 */
EXTERN_C INT WINAPI K7ModernShowCopyLocationDialog(
    _In_opt_ HWND ParentWindowHandle,
    _In_opt_ LPCWSTR Title,
    _In_opt_ LPCWSTR Subtitle,
    _In_opt_ LPCWSTR AdditionalInformation,
    _In_opt_ LPCWSTR InitialPath,
    _In_ BOOL ShowExtractAll,
    _In_ SUBCLASSPROC WindowSubclassHandler,
    _In_ LPVOID WindowSubclassContext);

/**
 * @brief Get the path of the copy location dialog.
 * @param WindowHandle A handle to the copy location dialog.
 * @return The path currently set.
 */
EXTERN_C LPCWSTR WINAPI K7ModernGetCopyLocationDialogPath(
    _In_ HWND WindowHandle);

/**
 * @brief Create the toolbar control for the main window.
 * @param ParentWindowHandle A handle to the owner window of the control to be
 *                           created. This parameter must be valid.
 * @param MoreMenuHandle A menu handle for the "More" menu. This parameter must
 *                       be valid.
 * @return The toolbar control instance pointer.
 */
EXTERN_C LPVOID WINAPI K7ModernCreateMainWindowToolBarPage(
    _In_ HWND ParentWindowHandle,
    _In_ HMENU MoreMenuHandle);

/**
 * @brief Show or hide the vault button of the main window toolbar.
 * @param WindowHandle The handle to the toolbar control which
 *                     K7ModernCreateMainWindowToolBarPage created the content
 *                     for.
 * @param Visible TRUE to show the button, FALSE to hide it.
 * @return If the function succeeds, it returns S_OK. Otherwise, it returns an
 *         HRESULT error code.
 * @remark The caller reads the vault setting and passes it in, because this
 *         library does not link the vault core. Call this after creating the
 *         toolbar and whenever the setting changes.
 */
EXTERN_C HRESULT WINAPI K7ModernSetMainWindowToolBarVaultButtonVisibility(
    _In_opt_ HWND WindowHandle,
    _In_ BOOL Visible);

/**
 * @brief Reread the language-dependent content of the main window toolbar.
 * @param WindowHandle The handle to the toolbar control which
 *                     K7ModernCreateMainWindowToolBarPage created the content
 *                     for.
 * @param MoreMenuHandle The menu handle for the "More" menu, rebuilt after the
 *                       language change.
 * @return If the function succeeds, it returns S_OK. Otherwise, it returns an
 *         HRESULT error code.
 * @remark Call this after the language override changed. The toolbar page
 *         cached the menu handle and the labels it was created with, so both
 *         the new menu and the new strings have to be handed over together.
 */
EXTERN_C HRESULT WINAPI K7ModernRefreshMainWindowToolBarPageLanguage(
    _In_opt_ HWND WindowHandle,
    _In_ HMENU MoreMenuHandle);

/**
 * @brief Create the status bar control for the main window.
 * @param ParentWindowHandle A handle to the owner window of the control to be
 *                           created. This parameter must be valid.
 * @return The status bar control instance pointer.
 */
EXTERN_C LPVOID WINAPI K7ModernCreateMainWindowStatusBarPage(
    _In_ HWND ParentWindowHandle);

/**
 * @brief Update the status texts of the main window status bar.
 * @param WindowHandle A handle to the main window status bar.
 * @param StatusText1 The first status text. If this parameter is nullptr, the
 *                    text is empty.
 * @param StatusText2 The second status text. If this parameter is nullptr, the
 *                    text is empty.
 * @param StatusText3 The third status text. If this parameter is nullptr, the
 *                    text is empty.
 * @param StatusText4 The fourth status text. If this parameter is nullptr, the
 *                    text is empty.
 */
EXTERN_C VOID WINAPI K7ModernUpdateMainWindowStatusBarStatus(
    _In_ HWND WindowHandle,
    _In_opt_ LPCWSTR StatusText1,
    _In_opt_ LPCWSTR StatusText2,
    _In_opt_ LPCWSTR StatusText3,
    _In_opt_ LPCWSTR StatusText4);

#endif // !NANAZIP_MODERN_EXPERIENCE
