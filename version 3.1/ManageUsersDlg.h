#pragma once

#include "afxdialogex.h"
#include <afxcmn.h>
#include "Database.h"
#include "resource.h"

class CManageUsersDlg : public CDialogEx
{
public:
    CManageUsersDlg(LocalDatabase& database, const AppUser& actor, CWnd* parent = nullptr);

    enum { IDD = IDD_MANAGE_USERS_DIALOG };

protected:
    void DoDataExchange(CDataExchange* pDX) override;
    BOOL OnInitDialog() override;
    DECLARE_MESSAGE_MAP()

    afx_msg void OnBnClickedCreateUser();
    afx_msg void OnBnClickedRefreshUsers();

private:
    LocalDatabase& m_database;
    AppUser m_actor;
    CListCtrl m_usersList;
    CEdit m_username;
    CEdit m_password;
    CEdit m_confirm;

    void LoadUsers();
};
