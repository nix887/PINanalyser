#include "pch.h"
#include "ManageUsersDlg.h"
#include "resource.h"

CManageUsersDlg::CManageUsersDlg(
    LocalDatabase& database, const AppUser& actor, CWnd* parent)
    : CDialogEx(IDD_MANAGE_USERS_DIALOG, parent),
      m_database(database),
      m_actor(actor)
{
}

void CManageUsersDlg::DoDataExchange(CDataExchange* pDX)
{
    CDialogEx::DoDataExchange(pDX);
    DDX_Control(pDX, IDC_MANAGE_USERS_LIST, m_usersList);
    DDX_Control(pDX, IDC_MANAGE_USERS_USERNAME, m_username);
    DDX_Control(pDX, IDC_MANAGE_USERS_PASSWORD, m_password);
    DDX_Control(pDX, IDC_MANAGE_USERS_CONFIRM, m_confirm);
}

BEGIN_MESSAGE_MAP(CManageUsersDlg, CDialogEx)
    ON_BN_CLICKED(IDC_MANAGE_USERS_CREATE, &CManageUsersDlg::OnBnClickedCreateUser)
    ON_BN_CLICKED(IDC_MANAGE_USERS_REFRESH, &CManageUsersDlg::OnBnClickedRefreshUsers)
END_MESSAGE_MAP()

BOOL CManageUsersDlg::OnInitDialog()
{
    CDialogEx::OnInitDialog();

    m_usersList.SetExtendedStyle(
        m_usersList.GetExtendedStyle() |
        LVS_EX_FULLROWSELECT |
        LVS_EX_GRIDLINES |
        LVS_EX_DOUBLEBUFFER);

    m_usersList.InsertColumn(0, L"Логин", LVCFMT_LEFT, 145);
    m_usersList.InsertColumn(1, L"Роль", LVCFMT_LEFT, 80);
    m_usersList.InsertColumn(2, L"Создан", LVCFMT_LEFT, 135);
    m_usersList.InsertColumn(3, L"Состояние", LVCFMT_LEFT, 90);

    LoadUsers();
    return TRUE;
}

void CManageUsersDlg::LoadUsers()
{
    m_usersList.DeleteAllItems();

    std::vector<UserListEntry> users;
    CString error;
    if (!m_database.ListUsers(m_actor, users, error)) {
        SetDlgItemText(IDC_MANAGE_USERS_STATUS, error);
        return;
    }

    int row = 0;
    for (const auto& user : users) {
        const int index = m_usersList.InsertItem(row, user.username);
        m_usersList.SetItemText(index, 1, user.role);
        m_usersList.SetItemText(index, 2, user.createdAt);
        m_usersList.SetItemText(index, 3,
            user.isActive ? L"Активен" : L"Отключён");
        ++row;
    }

    if (users.empty())
        SetDlgItemText(IDC_MANAGE_USERS_STATUS, L"Пользователи пока не созданы.");
    else {
        CString status;
        status.Format(L"Всего учётных записей: %u",
            static_cast<unsigned>(users.size()));
        SetDlgItemText(IDC_MANAGE_USERS_STATUS, status);
    }

    for (int column = 0; column < 4; ++column)
        m_usersList.SetColumnWidth(column, LVSCW_AUTOSIZE_USEHEADER);
}

void CManageUsersDlg::OnBnClickedRefreshUsers()
{
    LoadUsers();
}

void CManageUsersDlg::OnBnClickedCreateUser()
{
    CString username, password, confirm;
    m_username.GetWindowText(username);
    m_password.GetWindowText(password);
    m_confirm.GetWindowText(confirm);
    username.Trim();

    if (username.IsEmpty()) {
        AfxMessageBox(L"Введите логин нового пользователя.",
            MB_OK | MB_ICONWARNING);
        m_username.SetFocus();
        return;
    }

    if (password != confirm) {
        AfxMessageBox(L"Пароли не совпадают.",
            MB_OK | MB_ICONWARNING);
        m_confirm.SetFocus();
        return;
    }

    CString error;
    if (!m_database.CreateUserAsAdmin(m_actor, username, password, error)) {
        AfxMessageBox(error, MB_OK | MB_ICONERROR);
        return;
    }

    m_username.SetWindowText(L"");
    m_password.SetWindowText(L"");
    m_confirm.SetWindowText(L"");

    LoadUsers();
    AfxMessageBox(
        L"Пользователь создан. При первом входе ему потребуется сменить временный пароль.",
        MB_OK | MB_ICONINFORMATION);
    m_username.SetFocus();
}
