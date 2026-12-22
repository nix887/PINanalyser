#pragma once
#include "Database.h"
#include <string>

class CHistoryDlg : public CDialogEx
{
public:
    CHistoryDlg(LocalDatabase& database, const AppUser& user, CWnd* parent = nullptr);
protected:
    void DoDataExchange(CDataExchange* pDX) override;
    BOOL OnInitDialog() override;
    DECLARE_MESSAGE_MAP()
    afx_msg void OnBnClickedRefresh();
    afx_msg void OnBnClickedExport();
    afx_msg void OnBnClickedBackup();
    afx_msg void OnBnClickedRestore();
    afx_msg void OnLvnColumnclickHistoryList(NMHDR* pNMHDR, LRESULT* pResult);
private:
    LocalDatabase& m_database;
    AppUser m_user;
    CListCtrl m_list;
    CEdit m_filterUser, m_filterPin, m_filterFrom, m_filterTo, m_filterMinScore, m_filterMaxScore;
    std::vector<HistoryRecord> m_records;
    int m_sortColumn = 0;
    bool m_sortAscending = false;
    void ApplyFilters();
    void LoadRecords();
    static CString CsvEscape(const CString& value);
    static std::string ToUtf8(const CString& value);
};
