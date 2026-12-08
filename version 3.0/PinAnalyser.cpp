#include "pch.h"
#include "framework.h"
#include "PinAnalyser.h"
#include "PinAnalyserDlg.h"
#include "Database.h"
#include "LoginDlg.h"
#include "ChangePasswordDlg.h"
#include "PinCipher.h"

#ifdef _DEBUG
#define new DEBUG_NEW
#endif

BEGIN_MESSAGE_MAP(CPinAnalyserApp, CWinApp)
    ON_COMMAND(ID_HELP, &CWinApp::OnHelp)
END_MESSAGE_MAP()

CPinAnalyserApp::CPinAnalyserApp()
{
    m_dwRestartManagerSupportFlags = AFX_RESTART_MANAGER_SUPPORT_RESTART;
}

CPinAnalyserApp theApp;

BOOL CPinAnalyserApp::InitInstance()
{
    INITCOMMONCONTROLSEX initCtrls{};
    initCtrls.dwSize = sizeof(initCtrls);
    initCtrls.dwICC = ICC_WIN95_CLASSES | ICC_LISTVIEW_CLASSES;
    InitCommonControlsEx(&initCtrls);
    CWinApp::InitInstance();
    AfxEnableControlContainer();
    CMFCVisualManager::SetDefaultManager(RUNTIME_CLASS(CMFCVisualManagerWindows));
    SetRegistryKey(L"PinAnalyser");

    LocalDatabase database;
    CString error;
    const CString dbPath = LocalDatabase::GetDatabasePath();
    const bool firstLaunch = !dbPath.IsEmpty() && GetFileAttributesW(dbPath) == INVALID_FILE_ATTRIBUTES;
    if (!database.Connect(error)) {
        AfxMessageBox(L"Не удалось создать или открыть локальную базу данных PinAnalyser.\r\n\r\n" + error +
                      L"\r\n\r\nПроверьте, что у текущего Windows-пользователя есть права на папку LOCALAPPDATA.",
                      MB_OK | MB_ICONERROR);
        return FALSE;
    }
    if (firstLaunch) {
        CString notice;
        notice.Format(L"При первом запуске создана локальная база данных:\r\n%s\r\n\r\n"
                      L"Начальная учётная запись администратора:\r\nЛогин: admin\r\nПароль: administrator1\r\n\r\n"
                      L"При первом входе программа попросит сменить пароль.", dbPath.GetString());
        AfxMessageBox(notice, MB_OK | MB_ICONINFORMATION);
    }

    CLoginDlg login(database);
    if (login.DoModal() != IDOK) return FALSE;
    AppUser user = login.GetUser();

    if (user.mustChangePassword) {
        CChangePasswordDlg change(database, user);
        if (change.DoModal() != IDOK) {
            AfxMessageBox(L"Для учётной записи требуется сменить временный пароль. Приложение будет закрыто.", MB_OK | MB_ICONWARNING);
            return FALSE;
        }
        user.mustChangePassword = false;
    }

    CPinAnalyzerDlg dlg(database, user);
    m_pMainWnd = &dlg;
    dlg.DoModal();
    return FALSE;
}
