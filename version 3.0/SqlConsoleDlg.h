#pragma once

#include "afxdialogex.h"
#include <afxcmn.h>
#include "Database.h"
#include "resource.h"

class CSqlConsoleDlg : public CDialogEx
{
public:
    CSqlConsoleDlg(LocalDatabase& database, const AppUser& actor, CWnd* parent = nullptr);

    enum { IDD = IDD_SQL_CONSOLE_DIALOG };

protected:
    void DoDataExchange(CDataExchange* pDX) override;
    BOOL OnInitDialog() override;
    DECLARE_MESSAGE_MAP()

    afx_msg void OnBnClickedExecute();
    afx_msg void OnBnClickedRefreshSchema();
    afx_msg void OnNMDblclkSchemaTree(NMHDR* pNMHDR, LRESULT* pResult);

private:
    LocalDatabase& m_database;
    AppUser m_actor;
    CEdit m_query;
    CListCtrl m_results;
    CStatic m_status;
    CStatic m_relations;
    CTreeCtrl m_schemaTree;

    void ClearResults();
    void LoadSchemaTree();
    void InsertSelectedSchemaName();
};
