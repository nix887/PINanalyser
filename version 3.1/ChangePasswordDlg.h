#pragma once
#include "Database.h"

class CChangePasswordDlg : public CDialogEx
{
public:
    CChangePasswordDlg(LocalDatabase& database, const AppUser& user, CWnd* parent = nullptr);
protected:
    void DoDataExchange(CDataExchange* pDX) override;
    BOOL OnInitDialog() override;
    DECLARE_MESSAGE_MAP()
    afx_msg void OnBnClickedApply();
private:
    LocalDatabase& m_database;
    AppUser m_user;
    CEdit m_password;
    CEdit m_confirm;
};
