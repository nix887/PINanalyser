#include "pch.h"
#include "ChangePasswordDlg.h"
#include "PasswordHasher.h"
#include "resource.h"

CChangePasswordDlg::CChangePasswordDlg(LocalDatabase& database, const AppUser& user, CWnd* parent)
    : CDialogEx(IDD_CHANGE_PASSWORD_DIALOG, parent), m_database(database), m_user(user) {}

void CChangePasswordDlg::DoDataExchange(CDataExchange* pDX)
{
    CDialogEx::DoDataExchange(pDX);
    DDX_Control(pDX, IDC_CHANGE_PASSWORD, m_password);
    DDX_Control(pDX, IDC_CHANGE_CONFIRM, m_confirm);
}

BOOL CChangePasswordDlg::OnInitDialog()
{
    CDialogEx::OnInitDialog();
    SetWindowText(L"Смена пароля");
    SetDlgItemText(IDC_CHANGE_HINT, L"Для продолжения работы необходимо задать новый пароль (не менее 10 символов, буквы и цифры). ");
    m_password.SetFocus();
    return FALSE;
}

BEGIN_MESSAGE_MAP(CChangePasswordDlg, CDialogEx)
    ON_BN_CLICKED(IDC_CHANGE_APPLY, &CChangePasswordDlg::OnBnClickedApply)
END_MESSAGE_MAP()

void CChangePasswordDlg::OnBnClickedApply()
{
    CString password, confirm, error;
    m_password.GetWindowText(password);
    m_confirm.GetWindowText(confirm);
    if (password != confirm) { AfxMessageBox(L"Пароли не совпадают.", MB_OK | MB_ICONWARNING); return; }
    if (!PasswordHasher::IsStrongEnough(password)) {
        AfxMessageBox(L"Пароль должен содержать минимум 10 символов, включая буквы и цифры.", MB_OK | MB_ICONWARNING);
        return;
    }
    if (!m_database.ChangePassword(m_user, password, error)) { AfxMessageBox(error, MB_OK | MB_ICONERROR); return; }
    EndDialog(IDOK);
}
