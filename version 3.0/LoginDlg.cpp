#include "pch.h"
#include "LoginDlg.h"
#include "RegisterDlg.h"
#include "resource.h"

CLoginDlg::CLoginDlg(LocalDatabase& database, CWnd* parent) : CDialogEx(IDD_LOGIN_DIALOG, parent), m_database(database) {}

void CLoginDlg::DoDataExchange(CDataExchange* pDX)
{
    CDialogEx::DoDataExchange(pDX);
    DDX_Control(pDX, IDC_LOGIN_USERNAME, m_editUsername);
    DDX_Control(pDX, IDC_LOGIN_PASSWORD, m_editPassword);
}

BOOL CLoginDlg::OnInitDialog()
{
    CDialogEx::OnInitDialog();
    SetWindowText(L"Вход в PinAnalyser");
    m_editUsername.SetFocus();
    return FALSE;
}

BEGIN_MESSAGE_MAP(CLoginDlg, CDialogEx)
    ON_BN_CLICKED(IDC_LOGIN_BUTTON, &CLoginDlg::OnBnClickedLogin)
    ON_BN_CLICKED(IDC_LOGIN_REGISTER, &CLoginDlg::OnBnClickedRegister)
END_MESSAGE_MAP()

void CLoginDlg::OnBnClickedLogin()
{
    CString username, password, error;
    m_editUsername.GetWindowText(username);
    m_editPassword.GetWindowText(password);
    username.Trim();
    if (username.IsEmpty() || password.IsEmpty()) {
        AfxMessageBox(L"Введите имя пользователя и пароль.", MB_OK | MB_ICONINFORMATION);
        return;
    }
    if (!m_database.Authenticate(username, password, m_user, error)) {
        AfxMessageBox(error, MB_OK | MB_ICONWARNING);
        m_editPassword.SetWindowText(L"");
        m_editPassword.SetFocus();
        return;
    }
    m_editPassword.SetWindowText(L"");
    EndDialog(IDOK);
}

void CLoginDlg::OnBnClickedRegister()
{
    CRegisterDlg dlg(m_database, this);
    if (dlg.DoModal() == IDOK)
        AfxMessageBox(L"Регистрация завершена. Теперь войдите в систему.", MB_OK | MB_ICONINFORMATION);
}
