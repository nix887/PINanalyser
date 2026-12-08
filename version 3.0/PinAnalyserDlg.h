#pragma once
#include "afxdialogex.h"
#include "resource.h"
#include "Database.h"

class CPinAnalyzerDlg : public CDialogEx
{
public:
    CPinAnalyzerDlg(LocalDatabase& database, const AppUser& user, CWnd* pParent = nullptr);
protected:
    void DoDataExchange(CDataExchange* pDX) override;
    BOOL OnInitDialog() override;
    DECLARE_MESSAGE_MAP()
    afx_msg void OnBnClickedBtnLoad();
    afx_msg void OnBnClickedBtnAnalyze();
    afx_msg void OnBnClickedBtnSave();
    afx_msg void OnBnClickedHistory();
    afx_msg void OnBnClickedManageUsers();
    afx_msg void OnBnClickedSqlConsole();
private:
    LocalDatabase& m_database;
    AppUser m_user;
    CEdit m_editPin;
    CEdit m_editComment;
    CListBox m_listGood;
    CListBox m_listMedium;
    CListBox m_listBad;

    void ParseAndAnalyze(const CString& text, int mode);
};
