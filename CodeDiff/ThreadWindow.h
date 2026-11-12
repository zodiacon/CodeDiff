#pragma once

#include "DiffSource.h"
#include <MarkdownView.h>

// A review thread's window, in its annotation under the line (a child of the diff, which makes and drops it as the
// thread comes near the view and goes): the comments in a Markdown view, and under them a Reply button, or the box a
// comment is written in with Comment and Cancel (Ctrl+Enter, Esc). What's written goes to the owner as it changes, so
// the window can go and come back without losing it.
class CThreadWindow : public CWindowImpl<CThreadWindow> {
public:
	DECLARE_WND_CLASS_EX(L"CodeDiff_ThreadWindow", 0, COLOR_WINDOW)

	struct IOwner {
		virtual void OnThreadDraft(UINT key, std::wstring const& text) = 0;
		virtual void OnThreadPost(UINT key) = 0;
		virtual void OnThreadCancel(UINT key) = 0;
		virtual void OnThreadReply(UINT key) = 0;
	};

	CThreadWindow(IOwner* owner, UINT key) : m_Owner(owner), m_Key(key), m_Edit(this, 1) {
	}

	// the thread's comments and state (editing, posting, its draft)
	void Update(ReviewThread const& thread, bool canComment);
	void FocusEditor();
	// the room it needs at a width (DIPs)
	static int GetHeight(ReviewThread const& thread, bool canComment, int widthDips);

	BEGIN_MSG_MAP(CThreadWindow)
		MESSAGE_HANDLER(WM_CREATE, OnCreate)
		MESSAGE_HANDLER(WM_DESTROY, OnDestroy)
		MESSAGE_HANDLER(WM_SIZE, OnSize)
		MESSAGE_HANDLER(WM_ERASEBKGND, OnEraseBkgnd)
		MESSAGE_HANDLER(WM_CTLCOLORSTATIC, OnCtlColorStatic)
		COMMAND_ID_HANDLER(IDOK, OnPost)
		COMMAND_ID_HANDLER(IDCANCEL, OnCancel)
		COMMAND_ID_HANDLER(IdReply, OnReply)
		COMMAND_CODE_HANDLER(EN_CHANGE, OnEditChange)
		NOTIFY_CODE_HANDLER(MDVN_LINKCLICK, OnLinkClick)
	ALT_MSG_MAP(1)	// the edit box: Ctrl+Enter posts, Esc cancels
		MESSAGE_HANDLER(WM_KEYDOWN, OnEditKeyDown)
		MESSAGE_HANDLER(WM_CHAR, OnEditChar)
		MESSAGE_HANDLER(WM_GETDLGCODE, OnEditGetDlgCode)
	END_MSG_MAP()

private:
	enum { IdReply = 100, IdEdit, IdStatus };
	static constexpr int ButtonRowDips = 32, EditorDips = 96, PaddingDips = 6;

	LRESULT OnCreate(UINT, WPARAM, LPARAM, BOOL&);
	LRESULT OnDestroy(UINT, WPARAM, LPARAM, BOOL&);
	LRESULT OnSize(UINT, WPARAM, LPARAM, BOOL&);
	LRESULT OnPost(WORD, WORD, HWND, BOOL&);
	LRESULT OnCancel(WORD, WORD, HWND, BOOL&);
	LRESULT OnReply(WORD, WORD, HWND, BOOL&);
	LRESULT OnEditChange(WORD, WORD, HWND, BOOL&);
	LRESULT OnEditKeyDown(UINT, WPARAM, LPARAM, BOOL&);
	LRESULT OnEditChar(UINT, WPARAM, LPARAM, BOOL&);
	LRESULT OnEditGetDlgCode(UINT, WPARAM, LPARAM, BOOL&);
	LRESULT OnLinkClick(int, LPNMHDR, BOOL&);
	LRESULT OnEraseBkgnd(UINT, WPARAM, LPARAM, BOOL&);
	LRESULT OnCtlColorStatic(UINT, WPARAM, LPARAM, BOOL&);

	void Layout();
	int Scale(int dips) const;

	IOwner* m_Owner;
	UINT m_Key;
	CMarkdownViewCtrl m_View;
	CContainedWindowT<CEdit> m_Edit;
	CButton m_Post, m_Cancel, m_Reply;
	CStatic m_Status;		// "Posting...", or why it wasn't
	CFont m_Font;
	CBrush m_Back;			// the window's color in the mode (GetSysColor follows WTLHelper's dark mode)
	bool m_HasComments{ false }, m_Editing{ false }, m_CanComment{ false };
	bool m_Updating{ false };	// setting the edit's text: not the user's change
};
