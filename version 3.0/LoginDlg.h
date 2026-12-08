#pragma once
#include "Database.h"

class RegisterDlg;
class CLoginDlg : public CDialogEx
{
public:
    explicit CLoginDlg(LocalDatabase& database, CWnd* parent = nullptr);
    const AppUser& GetUser() const { return m_user; }
protected:
    void DoDataExchange(CDataExchange* pDX) override;
    BOOL OnInitDialog() override;
    DECLARE_MESSAGE_MAP()
    afx_msg void OnBnClickedLogin();
    afx_msg void OnBnClickedRegister();
private:
    LocalDatabase& m_database;
    CEdit m_editUsername;
    CEdit m_editPassword;
    AppUser m_user;
};
