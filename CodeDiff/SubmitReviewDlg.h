#pragma once

#include "resource.h"
#include "DiffSource.h"

// Edit > Submit Review: the verdict (Comment, Approve, Request changes) and a summary, for the pending comments.
class CSubmitReviewDlg : public CDialogImpl<CSubmitReviewDlg> {
public:
	enum { IDD = IDD_SUBMITREVIEW };

	int PendingCount{ 0 };	// in
	ReviewEvent Event{ ReviewEvent::Comment };	// out
	std::wstring Body;		// out

	BEGIN_MSG_MAP(CSubmitReviewDlg)
		MESSAGE_HANDLER(WM_INITDIALOG, OnInitDialog)
		COMMAND_ID_HANDLER(IDOK, OnOK)
		COMMAND_ID_HANDLER(IDCANCEL, OnCancel)
	END_MSG_MAP()

private:
	LRESULT OnInitDialog(UINT, WPARAM, LPARAM, BOOL&);
	LRESULT OnOK(WORD, WORD, HWND, BOOL&);
	LRESULT OnCancel(WORD, WORD, HWND, BOOL&);
};
