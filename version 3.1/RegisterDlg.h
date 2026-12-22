#pragma once
#include "Database.h"

class CRegisterDlg : public CDialogEx
{
public:
    explicit CRegisterDlg(LocalDatabase& database, CWnd* parent = nullptr);
protected:
    void DoDataExchange(CDataExchange* pDX) override;
    DECLARE_MESSAGE_MAP()
    afx_msg void OnBnClickedCreate();
private:
    LocalDatabase& m_database;
    CEdit m_username;
    CEdit m_password;
    CEdit m_confirm;
};
