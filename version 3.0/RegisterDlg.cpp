#include "pch.h"
#include "RegisterDlg.h"
#include "PasswordHasher.h"
#include "resource.h"

CRegisterDlg::CRegisterDlg(LocalDatabase& database, CWnd* parent) : CDialogEx(IDD_REGISTER_DIALOG, parent), m_database(database) {}

void CRegisterDlg::DoDataExchange(CDataExchange* pDX)
{
    CDialogEx::DoDataExchange(pDX);
    DDX_Control(pDX, IDC_REGISTER_USERNAME, m_username);
    DDX_Control(pDX, IDC_REGISTER_PASSWORD, m_password);
    DDX_Control(pDX, IDC_REGISTER_CONFIRM, m_confirm);
}

BEGIN_MESSAGE_MAP(CRegisterDlg, CDialogEx)
    ON_BN_CLICKED(IDC_REGISTER_CREATE, &CRegisterDlg::OnBnClickedCreate)
END_MESSAGE_MAP()

void CRegisterDlg::OnBnClickedCreate()
{
    CString username, password, confirm, error;
    m_username.GetWindowText(username);
    m_password.GetWindowText(password);
    m_confirm.GetWindowText(confirm);
    username.Trim();
    if (password != confirm) { AfxMessageBox(L"Пароли не совпадают.", MB_OK | MB_ICONWARNING); return; }
    if (!PasswordHasher::IsStrongEnough(password)) {
        AfxMessageBox(L"Пароль должен содержать минимум 10 символов, включая буквы и цифры.", MB_OK | MB_ICONWARNING);
        return;
    }
    if (!m_database.RegisterUser(username, password, error)) {
        AfxMessageBox(error, MB_OK | MB_ICONERROR);
        return;
    }
    EndDialog(IDOK);
}
