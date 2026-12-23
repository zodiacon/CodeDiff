// Unit tests for CodeDiff's logic: the parts that need no window and no network (GitHub links, decoding text, the
// syntax highlighter's tokens and line states, git's and GitHub's answers turned into files and threads, swapped
// sources, matching a submitted review's comments, quoting a command line). A console exe that returns the number of
// failed checks; the same tiny harness as wtlhelper's tests. The app's sources are compiled in (see the project).

#include "pch.h"
#include "GitHubUrl.h"
#include "TextDecoder.h"
#include "SyntaxHighlighter.h"
#include "DiffSource.h"
#include "GitSource.h"
#include "GitHubSource.h"
#include "GitHubClient.h"
#include "ProcessRunner.h"
#include "StringHelpers.h"
#include "LocalSources.h"
#include "Patch.h"
#include "Recent.h"
#include "PatchReader.h"
#include "PatchSource.h"
#include "FileAssociation.h"
#include "FindInFiles.h"
#include "FileIcon.h"
#include <cstdio>

CAppModule _Module;

// ---- Tiny harness ------------------------------------------------------------

static int g_checks = 0;
static int g_failures = 0;
static const wchar_t* g_currentTest = L"";

static void Check(bool ok, const char* expr, int line) {
	g_checks++;
	if (!ok) {
		g_failures++;
		wprintf(L"  FAIL  %s:%d  %S\n", g_currentTest, line, expr);
	}
}

static void CheckStr(const std::wstring& actual, const std::wstring& expected, const char* expr, int line) {
	g_checks++;
	if (actual != expected) {
		g_failures++;
		wprintf(L"  FAIL  %s:%d  %S\n        got:  \"%s\"\n        want: \"%s\"\n", g_currentTest, line, expr, actual.c_str(), expected.c_str());
	}
}

#define CHECK(expr)      Check((expr), #expr, __LINE__)
#define CHECK_STR(a, b)  CheckStr((a), (b), #a " == " #b, __LINE__)

static std::vector<void(*)()> g_tests;

#define TEST(name)															\
	static void name();														\
	static void Run_##name() {												\
		g_currentTest = L## #name;											\
		const int before = g_failures;										\
		name();																\
		wprintf(L"%s %s\n", before == g_failures ? L"  ok  " : L"  --  ", L## #name);	\
	}																		\
	static const bool Registered_##name = (g_tests.push_back(Run_##name), true);	\
	static void name()

// ---- Helpers --------------------------------------------------------------------

// fields joined with NULs, as git's -z output
static std::string Nul(std::initializer_list<const char*> fields) {
	std::string text;
	for (auto f : fields) {
		text += f;
		text += '\0';
	}
	return text;
}

// a line's styles, a character each: K keyword, T type, C comment, S string, N number, P preprocessor, G tag,
// A attribute, V variable, '.' plain
static std::wstring Styles(SyntaxHighlighter& h, std::wstring_view line, uint32_t state = 0, uint32_t* next = nullptr) {
	std::vector<DFVSTYLESPAN> spans;
	auto end = h.Tokenize(line, state, spans);
	if (next)
		*next = end;
	std::wstring result(line.size(), L'.');
	const wchar_t letters[] = L"KTCSNPGAV";
	for (auto& s : spans)
		for (size_t i = s.start; i < s.start + s.length && i < result.size(); i++)
			result[i] = letters[s.style];
	return result;
}

static SyntaxHighlighter For(PCWSTR path) {
	auto language = SyntaxHighlighter::FindLanguage(path);
	return SyntaxHighlighter(language);
}

// ---- GitHub links ------------------------------------------------------------------

TEST(GitHubUrl_PullRequests) {
	auto t = GitHubUrl::Parse(L"https://github.com/microsoft/wil/pull/674/files");
	CHECK(t.has_value());
	CHECK(t->Kind == GitHubKind::PullRequest);
	CHECK_STR(t->Host, L"github.com");
	CHECK_STR(t->GetRepo(), L"microsoft/wil");
	CHECK(t->Number == 674);
	CHECK_STR(t->ToString(), L"microsoft/wil#674");

	auto s = GitHubUrl::Parse(L"microsoft/wil#12");
	CHECK(s && s->Kind == GitHubKind::PullRequest && s->Number == 12);

	// no scheme, www, angle brackets and quotes around it, a fragment
	CHECK(GitHubUrl::Parse(L"github.com/o/r/pull/7")->Number == 7);
	CHECK_STR(GitHubUrl::Parse(L"https://www.github.com/o/r/pull/7")->Host, L"github.com");
	CHECK(GitHubUrl::Parse(L"<https://github.com/o/r/pull/8>")->Number == 8);
	CHECK(GitHubUrl::Parse(L"  \"https://github.com/o/r/pull/9#discussion_r1\"  ")->Number == 9);
	CHECK_STR(GitHubUrl::Parse(L"https://github.com/o/r.git/pull/1")->Repo, L"r");
}

TEST(GitHubUrl_Commits) {
	auto t = GitHubUrl::Parse(L"https://github.com/o/r/commit/abcdef123");
	CHECK(t && t->Kind == GitHubKind::Commit);
	CHECK_STR(t->Sha, L"abcdef123");
	// a pull request's commit is that commit
	auto c = GitHubUrl::Parse(L"https://github.com/o/r/pull/5/commits/deadbeef");
	CHECK(c && c->Kind == GitHubKind::Commit);
	CHECK_STR(c->Sha, L"deadbeef");
	auto s = GitHubUrl::Parse(L"o/r@main");
	CHECK(s && s->Kind == GitHubKind::Commit);
	CHECK_STR(s->Sha, L"main");
}

TEST(GitHubUrl_Compares) {
	auto t = GitHubUrl::Parse(L"https://github.com/o/r/compare/main...feature/x");
	CHECK(t && t->Kind == GitHubKind::Compare);
	CHECK_STR(t->Base, L"main");
	CHECK_STR(t->Head, L"feature/x");
	CHECK(t->ThreeDot);
	auto two = GitHubUrl::Parse(L"https://github.com/o/r/compare/v1..v2");
	CHECK(two && !two->ThreeDot);
	CHECK_STR(two->Head, L"v2");
	auto encoded = GitHubUrl::Parse(L"https://github.com/o/r/compare/main...feature%2Fy");
	CHECK(encoded.has_value());
	CHECK_STR(encoded->Head, L"feature/y");
	CHECK_STR(t->ToString(), L"o/r main...feature/x");
}

TEST(GitHubUrl_Enterprise) {
	auto t = GitHubUrl::Parse(L"https://GHE.Example.com/team/proj/pull/3");
	CHECK(t.has_value());
	CHECK_STR(t->Host, L"ghe.example.com");
	CHECK_STR(t->ToString(), L"ghe.example.com/team/proj#3");
	CHECK_STR(GitHubUrl::GetApiUrl(t->Host, L"https://api.github.com"), L"https://ghe.example.com/api/v3");
	CHECK_STR(GitHubUrl::GetApiUrl(L"github.com", L"https://api.github.com/"), L"https://api.github.com");
	CHECK_STR(GitHubUrl::GetApiUrl(L"github.com", L""), L"https://api.github.com");
}

TEST(GitHubUrl_NotLinks) {
	CHECK(!GitHubUrl::Parse(L""));
	CHECK(!GitHubUrl::Parse(L"hello"));
	CHECK(!GitHubUrl::Parse(L"https://github.com/o/r"));
	CHECK(!GitHubUrl::Parse(L"https://github.com/o/r/issues/1"));
	CHECK(!GitHubUrl::Parse(L"ftp://github.com/o/r/pull/1"));
	CHECK(!GitHubUrl::Parse(L"o/r#abc"));
	CHECK(!GitHubUrl::Parse(L"https://github.com/o/r/compare/main"));
	CHECK(!GitHubUrl::Parse(L"C:\\dev\\file.txt"));
}

// ---- Decoding text ----------------------------------------------------------------------

TEST(TextDecoder_Encodings) {
	auto utf8 = TextDecoder::Decode("h\xC3\xA9llo");
	CHECK(utf8.Encoding == TextEncoding::Utf8 && !utf8.Binary);
	CHECK_STR(utf8.Text, L"h\u00E9llo");

	auto bom = TextDecoder::Decode("\xEF\xBB\xBFhi");
	CHECK(bom.Encoding == TextEncoding::Utf8Bom);
	CHECK_STR(bom.Text, L"hi");

	auto le = TextDecoder::Decode(std::string_view("\xFF\xFEh\0i\0", 6));
	CHECK(le.Encoding == TextEncoding::Utf16LE && !le.Binary);
	CHECK_STR(le.Text, L"hi");

	auto be = TextDecoder::Decode(std::string_view("\xFE\xFF\0h\0i", 6));
	CHECK(be.Encoding == TextEncoding::Utf16BE);
	CHECK_STR(be.Text, L"hi");

	// not valid UTF-8: the ANSI code page
	auto ansi = TextDecoder::Decode("caf\xE9");
	CHECK(ansi.Encoding == TextEncoding::Ansi);
	CHECK(ansi.Text.size() == 4);

	auto empty = TextDecoder::Decode("");
	CHECK(empty.Text.empty() && !empty.Binary);
}

TEST(TextDecoder_Binary) {
	auto binary = TextDecoder::Decode(std::string_view("MZ\x90\0\x03\0\0\0", 8));
	CHECK(binary.Binary);
	CHECK(binary.Text.empty());
	// a NUL far into the file isn't looked for
	std::string late(9000, 'a');
	late += '\0';
	CHECK(!TextDecoder::Decode(late).Binary);
}

TEST(TextDecoder_EncodeRoundTrips) {
	std::wstring text = L"h\u00E9llo\r\nw\u00F6rld \u2194";
	for (auto encoding : { TextEncoding::Utf8, TextEncoding::Utf8Bom, TextEncoding::Utf16LE, TextEncoding::Utf16BE }) {
		std::string bytes;
		CHECK(TextDecoder::Encode(text, encoding, bytes));
		auto back = TextDecoder::Decode(bytes);
		CHECK(back.Encoding == encoding);
		CHECK_STR(back.Text, text);
	}
	std::string bytes;
	CHECK(TextDecoder::Encode(L"abc", TextEncoding::Utf8Bom, bytes) && bytes == "\xEF\xBB\xBF" "abc");
	CHECK(TextDecoder::Encode(L"", TextEncoding::Utf16LE, bytes) && bytes == "\xFF\xFE");
	// ANSI: what the code page holds, and false for what it doesn't (an emoji has no ANSI form)
	CHECK(TextDecoder::Encode(L"plain", TextEncoding::Ansi, bytes) && bytes == "plain");
	CHECK(!TextDecoder::Encode(L"x\U0001F600", TextEncoding::Ansi, bytes));
}

TEST(TextDecoder_LineBreaks) {
	CHECK_STR(std::wstring(TextDecoder::DetectLineBreak(L"a\nb\r\nc")), L"\n");
	CHECK_STR(std::wstring(TextDecoder::DetectLineBreak(L"a\r\nb\nc")), L"\r\n");
	CHECK_STR(std::wstring(TextDecoder::DetectLineBreak(L"a\rb")), L"\r");
	CHECK_STR(std::wstring(TextDecoder::DetectLineBreak(L"one line")), L"\r\n");
	CHECK(TextDecoder::EndsWithLineBreak(L"a\n") && TextDecoder::EndsWithLineBreak(L"a\r"));
	CHECK(!TextDecoder::EndsWithLineBreak(L"a") && !TextDecoder::EndsWithLineBreak(L""));
	// DiffView's CR LF joined lines back to the file's breaks, and its last one
	CHECK_STR(TextDecoder::WithLineBreaks(L"a\r\nb\r\nc", L"\n", true), L"a\nb\nc\n");
	CHECK_STR(TextDecoder::WithLineBreaks(L"a\r\nb", L"\r\n", false), L"a\r\nb");
	CHECK_STR(TextDecoder::WithLineBreaks(L"a\r\n\r\nb", L"\r", false), L"a\r\rb");
	// one empty line ("\n"): DiffView's text is empty, the break is the caller's to add
	CHECK_STR(TextDecoder::WithLineBreaks(L"", L"\n", true), L"\n");
	CHECK_STR(TextDecoder::WithLineBreaks(L"", L"\n", false), L"");
}

TEST(TextDecoder_WriteFile) {
	WCHAR temp[MAX_PATH];
	::GetTempPathW(MAX_PATH, temp);
	auto root = std::wstring(temp) + std::format(L"CodeDiffTests-{}", ::GetCurrentProcessId());
	auto path = root + LR"(\new\folder\file.txt)";
	CHECK(TextDecoder::GetWriteTime(path.c_str()) == 0);
	std::wstring error;
	// the folders are made
	CHECK(TextDecoder::WriteFile(path.c_str(), "first", error));
	std::string bytes;
	CHECK(TextDecoder::ReadFile(path.c_str(), bytes, error) && bytes == "first");
	auto written = TextDecoder::GetWriteTime(path.c_str());
	CHECK(written != 0);
	// replaced whole, nothing left beside it
	CHECK(TextDecoder::WriteFile(path.c_str(), "second, longer", error));
	CHECK(TextDecoder::ReadFile(path.c_str(), bytes, error) && bytes == "second, longer");
	CHECK(!::PathFileExistsW((path + L".codediff-saving").c_str()));
	// a read-only file isn't written over
	::SetFileAttributesW(path.c_str(), FILE_ATTRIBUTE_READONLY);
	CHECK(!TextDecoder::WriteFile(path.c_str(), "third", error));
	CHECK(!error.empty());
	CHECK(TextDecoder::ReadFile(path.c_str(), bytes, error) && bytes == "second, longer");
	::SetFileAttributesW(path.c_str(), FILE_ATTRIBUTE_NORMAL);
	::DeleteFileW(path.c_str());
	::DeleteFileW((path + L".codediff-saving").c_str());
	::RemoveDirectoryW((root + LR"(\new\folder)").c_str());
	::RemoveDirectoryW((root + LR"(\new)").c_str());
	::RemoveDirectoryW(root.c_str());
}

TEST(Sources_LocalPaths) {
	LocalFilePairSource pair(LR"(C:\a\x.txt)", LR"(C:\b\y.txt)");
	FileEntry any;
	CHECK_STR(pair.GetLocalPath(any, false), LR"(C:\a\x.txt)");
	CHECK_STR(pair.GetLocalPath(any, true), LR"(C:\b\y.txt)");

	// a root given with a trailing backslash, one without
	auto folders = std::make_shared<LocalFolderSource>(LR"(C:\left\)", LR"(C:\right)", L".git");
	FileEntry added;
	added.NewPath = LR"(sub\new.txt)";
	added.Status = FileStatus::Added;
	// the side the file isn't on: where a copy goes
	CHECK_STR(folders->GetLocalPath(added, false), LR"(C:\left\sub\new.txt)");
	CHECK_STR(folders->GetLocalPath(added, true), LR"(C:\right\sub\new.txt)");
	// swapped: the sides turned around
	auto swapped = folders->Swapped();
	CHECK_STR(swapped->GetLocalPath(added.Swapped(), true), LR"(C:\left\sub\new.txt)");

	// GitHub's sides can't be saved
	GitHubTarget target;
	target.Host = L"github.com";
	target.Owner = L"o";
	target.Repo = L"r";
	target.Number = 1;
	GitHubSource github(target, L"https://api.github.com");
	CHECK(github.GetLocalPath(added, true).empty());
}

// ---- Syntax highlighting --------------------------------------------------------------------

TEST(Syntax_Languages) {
	CHECK_STR(SyntaxHighlighter::GetName(SyntaxHighlighter::FindLanguage(L"src/a.cpp")), L"C++");
	CHECK_STR(SyntaxHighlighter::GetName(SyntaxHighlighter::FindLanguage(L"C:\\x\\App.RC")), L"C++");
	CHECK_STR(SyntaxHighlighter::GetName(SyntaxHighlighter::FindLanguage(L"build/CMakeLists.txt")), L"CMake");
	CHECK_STR(SyntaxHighlighter::GetName(SyntaxHighlighter::FindLanguage(L"X.VCXPROJ")), L"XML");
	CHECK_STR(SyntaxHighlighter::GetName(SyntaxHighlighter::FindLanguage(L"dir/build.cmd")), L"Batch");
	CHECK_STR(SyntaxHighlighter::GetName(SyntaxHighlighter::FindLanguage(L"a.tsx")), L"JavaScript");
	CHECK(SyntaxHighlighter::FindLanguage(L"readme.unknown") == nullptr);
	CHECK(SyntaxHighlighter::FindLanguage(L"Makefile") == nullptr);
}

TEST(Syntax_CppLine) {
	auto h = For(L"a.cpp");
	CHECK_STR(Styles(h, L"int x = 42; // hi"), L"TTT.....NN..CCCCC");
	CHECK_STR(Styles(h, L"return \"a\\\"b\";"), L"KKKKKK.SSSSSS.");
	CHECK_STR(Styles(h, L"#include <vector>"), L"PPPPPPPP.SSSSSSSS");
	CHECK_STR(Styles(h, L"  #define X 1"), L"..PPPPPPP...N");
	CHECK_STR(Styles(h, L"char c = 'x';"), L"TTTT.....SSS.");
	CHECK_STR(Styles(h, L"x = 1.5e-3f;"), L"....NNNNNNN.");
}

TEST(Syntax_CppStates) {
	auto h = For(L"a.cpp");
	// a block comment across lines
	auto states = h.ComputeStates(L"int a; /* one\r\n two */ int b;\r\nint c;");
	CHECK(states.size() == 3);
	CHECK(states[0] == 0);
	CHECK(states[1] != 0);
	CHECK(states[2] == 0);
	CHECK_STR(Styles(h, L" two */ int b;", states[1]), L"CCCCCCC.TTT...");

	// a raw string with a delimiter, and a ")\"" inside it that doesn't end it
	auto raw = h.ComputeStates(L"auto s = R\"x(one\n)\" still\n)x\"; int y;");
	CHECK(raw.size() == 3);
	CHECK_STR(Styles(h, L")\" still", raw[1]), L"SSSSSSSS");
	CHECK_STR(Styles(h, L")x\"; int y;", raw[2]), L"SSS..TTT...");

	// CR alone breaks lines too (as DiffView splits them); no line after the last break
	CHECK(h.ComputeStates(L"a\rb\nc\r\n").size() == 3);
	CHECK(h.ComputeStates(L"").empty());
}

TEST(Syntax_OtherLanguages) {
	auto cs = For(L"a.cs");
	auto states = cs.ComputeStates(L"var p = @\"C:\\Temp\\\nsecond\"; int x;");
	CHECK(states.size() == 2 && states[1] != 0);
	CHECK_STR(Styles(cs, L"second\"; int x;", states[1]), L"SSSSSSS..TTT...");

	auto py = For(L"a.py");
	auto ps = py.ComputeStates(L"\"\"\"doc\nstring\"\"\"\nx = 1  # c");
	CHECK(ps.size() == 3 && ps[1] != 0 && ps[2] == 0);
	CHECK_STR(Styles(py, L"x = 1  # c", ps[2]), L"....N..CCC");
	CHECK_STR(Styles(py, L"@decorator"), L"PPPPPPPPPP");

	auto json = For(L"a.json");
	CHECK_STR(Styles(json, L"\"key\": \"value\", \"n\": true"), L"AAAAA..SSSSSSS..AAA..KKKK");

	auto bat = For(L"a.cmd");
	CHECK_STR(Styles(bat, L"REM a comment"), L"CCCCCCCCCCCCC");
	CHECK_STR(Styles(bat, L"echo %PATH% %%i"), L"KKKK.VVVVVV.VVV");
	CHECK_STR(Styles(bat, L":label"), L"KKKKKK");

	auto pwsh = For(L"a.ps1");
	CHECK_STR(Styles(pwsh, L"if ($a -eq 1) { }"), L"KK..VV.KKK.N.....");
	auto here = pwsh.ComputeStates(L"$s = @\"\ntext\n\"@");
	CHECK(here.size() == 3 && here[1] != 0 && here[2] != 0);

	auto yaml = For(L"ci.yml");
	CHECK_STR(Styles(yaml, L"name: Build # c"), L"AAAA........CCC");
}

TEST(Syntax_Markup) {
	auto xml = For(L"a.xml");
	CHECK_STR(Styles(xml, L"<a href=\"x\">t &amp;</a>"), L"GG.AAAA.SSSG..NNNNNGGGG");
	// a tag over two lines: the second line starts in it
	uint32_t next = 0;
	Styles(xml, L"<Item Include=\"a\"", 0, &next);
	CHECK(next != 0);
	CHECK_STR(Styles(xml, L"      Condition=\"b\">", next), L"......AAAAAAAAA.SSSG");
	auto comment = xml.ComputeStates(L"<!-- one\ntwo -->\n<x/>");
	CHECK(comment[1] != 0 && comment[2] == 0);
}

// the styles of each line of a text, from its start state
static std::vector<std::wstring> AllStyles(SyntaxHighlighter& h, std::vector<std::wstring> const& lines) {
	std::wstring text;
	for (auto& line : lines)
		text += line + L"\n";
	auto states = h.ComputeStates(text);
	std::vector<std::wstring> result;
	for (size_t i = 0; i < lines.size() && i < states.size(); i++)
		result.push_back(Styles(h, lines[i], states[i]));
	result.resize(lines.size());
	return result;
}

TEST(Syntax_Markdown) {
	CHECK_STR(SyntaxHighlighter::GetName(SyntaxHighlighter::FindLanguage(L"docs/README.md")), L"Markdown");
	auto h = For(L"a.md");
	CHECK_STR(Styles(h, L"## Use int"), L"KKKKKKKKKK");
	CHECK_STR(Styles(h, L"#define"), L".......");
	CHECK_STR(Styles(h, L"return `int x` for"), L".......SSSSSSS....");
	CHECK_STR(Styles(h, L"``a`b`` \\`c`"), L"SSSSSSS.....");
	uint32_t next = 1;
	CHECK_STR(Styles(h, L"```int``` x", 0, &next), L"SSSSSSSSS..");
	CHECK(next == 0);

	// C++ in a fence, its states carried from line to line, and text after it
	auto s = AllStyles(h, { L"int x;", L"```cpp", L"#include <a>", L"int x; /* a", L"`` b */ return 1;", L"```", L"int x;" });
	CHECK_STR(s[0], L"......");
	CHECK_STR(s[1], L"PPPPPP");
	CHECK_STR(s[2], L"PPPPPPPP.SSS");
	CHECK_STR(s[3], L"TTT....CCCC");
	CHECK_STR(s[4], L"CCCCCCC.KKKKKK.N.");
	CHECK_STR(s[5], L"PPP");
	CHECK_STR(s[6], L"......");

	// the fence ends what the code left open
	s = AllStyles(h, { L"```cpp", L"/* open", L"```", L"text", L"```c", L"int x;" });
	CHECK_STR(s[3], L"....");
	CHECK_STR(s[5], L"TTT...");
}

TEST(Syntax_MarkdownFences) {
	auto h = For(L"a.md");
	// how the language can be named
	for (auto info : { L"c", L"C++", L" cpp", L"hpp", L"{.cpp .numberLines}", L"cpp{1,3}", L"cpp title=\"a\"", L"cpp:a.cpp", L"csharp", L"java" })
		CHECK_STR(AllStyles(h, { std::wstring(L"```") + info, L"return" })[1], L"KKKKKK");
	// none, unknown, and Markdown: plain, a heading's # too
	for (auto info : { L"", L"text", L"whatever", L"md" })
		CHECK_STR(AllStyles(h, { std::wstring(L"```") + info, L"# return" })[1], L"........");

	// only a fence of the same character, as long, with nothing after it, closes
	auto s = AllStyles(h, { L"~~~~cpp", L"~~~", L"````", L"~~~~ x", L"int", L"~~~~~", L"int" });
	CHECK_STR(s[4], L"TTT");
	CHECK_STR(s[5], L"PPPPP");
	CHECK_STR(s[6], L"...");

	// in a list, and in a block quote (which ends it)
	s = AllStyles(h, { L"1. ```cpp", L"   int x;", L"   ```", L"   int x;" });
	CHECK_STR(s[0], L"...PPPPPP");
	CHECK_STR(s[1], L"...TTT...");
	CHECK_STR(s[2], L"...PPP");
	CHECK_STR(s[3], L".........");
	s = AllStyles(h, { L"> ```cpp", L"> int x;", L"int x;" });
	CHECK_STR(s[1], L"..TTT...");
	CHECK_STR(s[2], L"......");

	// XML's states too
	s = AllStyles(h, { L"```xml", L"<a", L"b=\"c\"/>", L"```" });
	CHECK_STR(s[2], L"A.SSSGG");
}

// ---- Files and sources ----------------------------------------------------------------------

TEST(FileEntry_Swapped) {
	FileEntry file;
	file.NewPath = L"new.txt";
	file.NewRef = L"o/r@head";
	file.OldRef = L"o/r@base";
	file.Status = FileStatus::Added;
	file.Additions = 5;
	file.Deletions = 1;
	ReviewThread thread;
	thread.Right = true;
	file.Threads.push_back(thread);

	auto swapped = file.Swapped();
	CHECK(swapped.Status == FileStatus::Deleted);
	CHECK_STR(swapped.OldPath, L"new.txt");
	CHECK(swapped.NewPath.empty());
	CHECK_STR(swapped.OldRef, L"o/r@head");
	CHECK(swapped.Additions == 1 && swapped.Deletions == 5);
	CHECK(!swapped.Threads[0].Right);
	CHECK(swapped.Swapped().Status == FileStatus::Added);
}

// a source that says what it was asked
class FakeSource : public IDiffSource {
public:
	mutable bool LastRight{ false };
	mutable std::wstring LastPath;
	mutable CommentRequest LastRequest;

	std::wstring GetTitle() const override { return L"fake"; }
	std::wstring GetDescription() const override { return L"fake"; }
	bool IsSingleFile() const override { return false; }
	std::wstring GetDisplayPath(FileEntry const& file, bool right) const override { return right ? file.NewPath : file.OldPath; }
	std::wstring GetPatchPath(FileEntry const& file, bool right) const override { return GetDisplayPath(file, right); }
	bool Enumerate(SourceListing& listing, std::atomic<int>&, std::stop_token, std::wstring&) const override {
		FileEntry file;
		file.OldPath = L"gone.txt";
		file.Status = FileStatus::Deleted;
		listing.Files.push_back(file);
		listing.Title = L"T";
		return true;
	}
	bool LoadText(FileEntry const& file, bool right, DecodedText& text, std::stop_token, std::wstring&) const override {
		LastRight = right;
		LastPath = right ? file.NewPath : file.OldPath;
		text.Text = LastPath;
		return true;
	}
	bool CanComment() const override { return true; }
	bool PostComment(FileEntry const&, CommentRequest const& request, ReviewComment&, int64_t&, std::stop_token, std::wstring&) const override {
		LastRequest = request;
		return true;
	}
};

TEST(SwappedSource_TurnsAround) {
	auto inner = std::make_shared<FakeSource>();
	auto swapped = inner->Swapped();
	SourceListing listing;
	std::atomic<int> progress;
	std::wstring error;
	CHECK(swapped->Enumerate(listing, progress, {}, error));
	CHECK(listing.Files.size() == 1);
	CHECK(listing.Files[0].Status == FileStatus::Added);
	CHECK_STR(listing.Files[0].NewPath, L"gone.txt");
	CHECK_STR(listing.Title, L"T (swapped)");

	// the right side of the swapped is the inner's left
	DecodedText text;
	CHECK(swapped->LoadText(listing.Files[0], true, text, {}, error));
	CHECK(!inner->LastRight);
	CHECK_STR(text.Text, L"gone.txt");

	CommentRequest request;
	request.Right = true;
	request.Line = 3;
	ReviewComment posted;
	int64_t id = 0;
	CHECK(swapped->CanComment());
	CHECK(swapped->PostComment(listing.Files[0], request, posted, id, {}, error));
	CHECK(!inner->LastRequest.Right && inner->LastRequest.Line == 3);
	// swapping back is the inner one
	CHECK(swapped->Swapped().get() == inner.get());
}

TEST(FindPostedComment_Matches) {
	FileEntry file;
	file.OldPath = file.NewPath = L"src/a.cpp";
	ReviewThread thread;
	thread.Right = true;
	thread.Line = 10;
	thread.PendingBody = L"Looks off\r\nhere.  ";

	std::vector<PostedComment> posted(3);
	posted[0] = { L"src/other.cpp", true, 0, 1, { L"me", L"", L"Looks off\nhere." } };
	posted[1] = { L"src/a.cpp", true, 0, 2, { L"me", L"", L"Something else" } };
	posted[2] = { L"src/a.cpp", true, 0, 3, { L"me", L"", L"Looks off\nhere." } };
	// by text when the listing has no line: CR LF against LF, trailing space
	auto match = FindPostedComment(posted, file, thread);
	CHECK(match == &posted[2]);
	// matched ones (id 0) are taken
	posted[2].Id = 0;
	CHECK(FindPostedComment(posted, file, thread) == nullptr);
	// by line and side when it has them
	std::vector<PostedComment> byLine{ { L"src/a.cpp", false, 10, 7, {} }, { L"src/a.cpp", true, 10, 8, {} } };
	CHECK(FindPostedComment(byLine, file, thread) == &byLine[1]);
}

// ---- git -------------------------------------------------------------------------------------

TEST(Git_NameStatus) {
	auto output = Nul({ "M", "a.txt", "A", "new.txt", "D", "old.txt", "R087", "from.cpp", "to.cpp", "C100", "src.h", "copy.h",
		"M", "dir/\xC3\xBC.txt" });
	auto files = GitSource::ParseNameStatus(output, L"base", L"head");
	CHECK(files.size() == 6);
	if (files.size() < 6)
		return;
	CHECK(files[0].Status == FileStatus::Modified);
	CHECK_STR(files[0].OldRef, L"base");
	CHECK_STR(files[0].NewRef, L"head");
	CHECK(files[1].Status == FileStatus::Added && files[1].OldPath.empty() && files[1].OldRef.empty());
	CHECK(files[2].Status == FileStatus::Deleted && files[2].NewPath.empty() && files[2].NewRef.empty());
	CHECK(files[3].Status == FileStatus::Renamed);
	CHECK_STR(files[3].OldPath, L"from.cpp");
	CHECK_STR(files[3].NewPath, L"to.cpp");
	// a copy is a new file
	CHECK(files[4].Status == FileStatus::Added && files[4].OldPath.empty());
	CHECK_STR(files[4].NewPath, L"copy.h");
	CHECK_STR(files[5].NewPath, L"dir/\u00FC.txt");

	// a rename cut short: what's whole
	auto cut = GitSource::ParseNameStatus(Nul({ "M", "a", "R100", "only" }), L"b", L"h");
	CHECK(cut.size() == 1);
	CHECK(GitSource::ParseNameStatus("", L"b", L"h").empty());
}

// ---- GitHub's answers ------------------------------------------------------------------------

TEST(GitHub_FileEntries) {
	using nlohmann::json;
	auto added = GitHubSource::ToFileEntry(json{ { "filename", "a.cpp" }, { "status", "added" }, { "additions", 5 }, { "deletions", 0 } }, L"o/r@b", L"o/r@h");
	CHECK(added.Status == FileStatus::Added && added.OldPath.empty());
	CHECK_STR(added.NewPath, L"a.cpp");
	CHECK(added.Additions == 5);
	// both refs, even for the side the file isn't on (a comment on it needs the head)
	CHECK_STR(added.OldRef, L"o/r@b");
	CHECK_STR(added.NewRef, L"o/r@h");

	auto removed = GitHubSource::ToFileEntry(json{ { "filename", "b.cpp" }, { "status", "removed" } }, L"x", L"y");
	CHECK(removed.Status == FileStatus::Deleted && removed.NewPath.empty());

	auto renamed = GitHubSource::ToFileEntry(json{ { "filename", "new/c.cpp" }, { "status", "renamed" }, { "previous_filename", "old/c.cpp" } }, L"x", L"y");
	CHECK(renamed.Status == FileStatus::Renamed);
	CHECK_STR(renamed.OldPath, L"old/c.cpp");
	CHECK_STR(renamed.NewPath, L"new/c.cpp");

	CHECK(GitHubSource::ToFileEntry(json{ { "filename", "d" }, { "status", "modified" } }, L"x", L"y").Status == FileStatus::Modified);
	CHECK(GitHubSource::ToFileEntry(json{ { "filename", "d" }, { "status", "changed" } }, L"x", L"y").Status == FileStatus::Modified);
	CHECK(GitHubSource::ToFileEntry(json{ { "filename", "d" }, { "status", "unchanged" } }, L"x", L"y").Status == FileStatus::Identical);
	CHECK(GitHubSource::ToFileEntry(json{ { "filename", "d" }, { "status", "copied" } }, L"x", L"y").Status == FileStatus::Added);
	// no counts: not known
	CHECK(GitHubSource::ToFileEntry(json{ { "filename", "d" }, { "status", "modified" } }, L"x", L"y").Additions == -1);
}

TEST(GitHub_ReviewThreads) {
	using nlohmann::json;
	std::vector<FileEntry> files(2);
	files[0].OldPath = files[0].NewPath = L"a.cpp";
	files[1].OldPath = L"gone.cpp";	// deleted: no right side
	std::vector<json> comments{
		json{ { "id", 1 }, { "path", "a.cpp" }, { "line", 10 }, { "side", "RIGHT" }, { "body", "first" }, { "user", { { "login", "ann" } } }, { "created_at", "2026-01-15T10:22:33Z" } },
		json{ { "id", 2 }, { "in_reply_to_id", 1 }, { "path", "a.cpp" }, { "line", 10 }, { "side", "RIGHT" }, { "body", "reply" }, { "user", { { "login", "bob" } } } },
		json{ { "id", 3 }, { "path", "a.cpp" }, { "line", nullptr }, { "side", "RIGHT" }, { "body", "outdated" } },
		json{ { "id", 4 }, { "path", "a.cpp" }, { "line", 5 }, { "start_line", 3 }, { "side", "LEFT" }, { "body", "range" } },
		json{ { "id", 5 }, { "path", "elsewhere.cpp" }, { "line", 1 }, { "side", "RIGHT" }, { "body", "not ours" } },
		json{ { "id", 6 }, { "path", "gone.cpp" }, { "line", 2 }, { "side", "RIGHT" }, { "body", "no such side" } },
		json{ { "id", 7 }, { "in_reply_to_id", 2 }, { "path", "a.cpp" }, { "line", 10 }, { "side", "RIGHT" }, { "body", "reply to the reply" } },
	};
	GitHubSource::AttachReviewComments(files, comments);
	auto& threads = files[0].Threads;
	CHECK(threads.size() == 2);
	if (threads.size() < 2)
		return;
	CHECK(threads[0].Id == 1 && threads[0].Right && threads[0].Line == 10);
	CHECK(threads[0].Comments.size() == 3);
	CHECK_STR(threads[0].Comments[0].Author, L"ann");
	CHECK_STR(threads[0].Comments[0].Date, L"2026-01-15 10:22");
	CHECK_STR(threads[0].Comments[1].Body, L"reply");
	CHECK_STR(threads[0].Comments[2].Body, L"reply to the reply");
	CHECK(!threads[1].Right && threads[1].Line == 5 && threads[1].StartLine == 3);
	CHECK(files[0].OutdatedThreads == 1);
	CHECK(files[1].Threads.empty() && files[1].OutdatedThreads == 1);
}

TEST(GitHub_NextLink) {
	CHECK_STR(GetNextLink(L"<https://api.github.com/x?page=2>; rel=\"next\", <https://api.github.com/x?page=5>; rel=\"last\""),
		L"https://api.github.com/x?page=2");
	CHECK_STR(GetNextLink(L"<https://api.github.com/x?page=1>; rel=\"prev\", <https://api.github.com/x?page=3>; rel=\"next\""),
		L"https://api.github.com/x?page=3");
	CHECK_STR(GetNextLink(L"<https://api.github.com/x?page=1>; rel=\"first\""), L"");
	CHECK_STR(GetNextLink(L""), L"");
}

TEST(GitHub_SsoUrl) {
	CHECK_STR(GetSsoUrl(L"required; url=https://github.com/orgs/acme/sso?authorization_request=ABC123"),
		L"https://github.com/orgs/acme/sso?authorization_request=ABC123");
	CHECK_STR(GetSsoUrl(L"required; url=https://github.com/orgs/acme/sso?x=1; more"), L"https://github.com/orgs/acme/sso?x=1");
	CHECK_STR(GetSsoUrl(L"partial-results; organizations=21955855"), L"");
	CHECK_STR(GetSsoUrl(L"required; url=javascript:alert(1)"), L"");
	CHECK_STR(GetSsoUrl(L""), L"");
	// the message Explain writes, and one a caller prefixed
	CHECK_STR(FindSsoUrl(L"The review wasn't submitted.\n\nThe organization uses SAML...\n\nAuthorize it here:\nhttps://github.com/orgs/acme/sso?a=1\n\nThen try again (F5)."),
		L"https://github.com/orgs/acme/sso?a=1");
	CHECK_STR(FindSsoUrl(L"GitHub refused the request: Forbidden"), L"");
}

// ---- Find in Files ----------------------------------------------------------------------------------

TEST(FindInFiles_Line) {
	FindOptions o{ L"Foo" };
	CHECK(FindInFiles::FindInLine(L"a foo b", o) == 2);		// the case ignored
	o.MatchCase = true;
	CHECK(FindInFiles::FindInLine(L"a foo b", o) == -1);
	CHECK(FindInFiles::FindInLine(L"a Foo b", o) == 2);
	CHECK(FindInFiles::FindInLine(L"Foo Foo", o, 1) == 4);	// from a column
	o = { L"count", false, true };
	CHECK(FindInFiles::FindInLine(L"counter = count;", o) == 10);	// a whole word: not in "counter"
	CHECK(FindInFiles::FindInLine(L"my_count", o) == -1);			// '_' is a word's
	CHECK(FindInFiles::FindInLine(L"(count)", o) == 1);
	o.Text = L".x";	// starts with a non-word character: only its word end counts
	CHECK(FindInFiles::FindInLine(L"a.x", o) == 1);
	CHECK(FindInFiles::FindInLine(L"a.xy", o) == -1);
	o = { L"" };
	CHECK(FindInFiles::FindInLine(L"anything", o) == -1);
	o = { L"\x00C9t\x00C9" };	// "ÉtÉ" matches "été" ignoring case
	CHECK(FindInFiles::FindInLine(L"l'\x00E9t\x00E9", o) == 2);
}

TEST(FindInFiles_Text) {
	std::vector<FindMatch> m;
	FindInFiles::FindInText(L"one\r\ntwo two\nthree\rtwo", true, { L"two" }, m);
	CHECK(m.size() == 2);
	if (m.size() == 2) {
		CHECK(m[0].Line == 2 && m[0].Column == 0 && m[0].Length == 3 && m[0].Count == 2 && m[0].Right);
		CHECK_STR(m[0].Text, L"two two");
		CHECK(m[1].Line == 4 && m[1].Count == 1);
	}
}

TEST(FindInFiles_File) {
	// line 1 unchanged, "old x" removed, "new x" added; the unchanged line moved down one on the right
	std::wstring left = L"x = 1\nold x\nend", right = L"top\nx = 1\nnew x\nend";
	FindOptions o{ L"x" };
	auto both = FindInFiles::FindInFile(left, right, true, true, o);
	// the right's two lines, then the left's removed one; the unchanged "x = 1" once
	CHECK(both.size() == 3);
	if (both.size() == 3) {
		CHECK(both[0].Right && both[0].Line == 2);
		CHECK(both[1].Right && both[1].Line == 3);
		CHECK(!both[2].Right && both[2].Line == 2);
		CHECK_STR(both[2].Text, L"old x");
	}
	o.Sides = FindSides::New;
	CHECK(FindInFiles::FindInFile(left, right, true, true, o).size() == 2);
	o.Sides = FindSides::Old;
	auto old = FindInFiles::FindInFile(left, right, true, true, o);
	CHECK(old.size() == 2 && !old[0].Right && old[0].Line == 1);
	// a deleted file has only its old side: looked at even when only the new side is asked for
	o.Sides = FindSides::New;
	auto deleted = FindInFiles::FindInFile(left, L"", true, false, o);
	CHECK(deleted.size() == 2 && !deleted[0].Right);
	// two identical lines on the left, one on the right: one of the left's is left over
	o.Sides = FindSides::Both;
	auto dup = FindInFiles::FindInFile(L"x\nx", L"x", true, true, o);
	CHECK(dup.size() == 2 && dup[0].Right && !dup[1].Right);
}

TEST(FindInFiles_Patch) {
	std::wstring patch =
		L"diff --git a/f.c b/f.c\n"
		L"--- a/f.c\n+++ b/f.c\n"
		L"@@ -10,3 +10,3 @@ int main()\n"
		L" keep x\n"
		L"-old x\n"
		L"+new x\n"
		L"\n"	// a trimmed empty context line
		L"@@ -40 +40,2 @@\n"
		L" x at 40\n"
		L"+x added\n"
		L"\\ No newline at end of file\n";
	FindOptions o{ L"x" };
	auto both = FindInFiles::FindInPatch(patch, o);
	// right: 10 (context), 11, 40 (context), 41; left: 11
	CHECK(both.size() == 5);
	if (both.size() == 5) {
		CHECK(both[0].Right && both[0].Line == 10);
		CHECK(both[1].Right && both[1].Line == 11);
		CHECK_STR(both[1].Text, L"new x");
		CHECK(both[2].Right && both[2].Line == 40);
		CHECK(both[3].Right && both[3].Line == 41);
		CHECK(!both[4].Right && both[4].Line == 11);
	}
	o.Sides = FindSides::Old;
	auto old = FindInFiles::FindInPatch(patch, o);
	// the context lines as the old side's: 10, 11, 40
	CHECK(old.size() == 3 && !old[0].Right && old[0].Line == 10 && old[2].Line == 40);
	// a deleted file's patch: only old lines, looked at even for the new side
	o.Sides = FindSides::New;
	auto deleted = FindInFiles::FindInPatch(L"@@ -1,2 +0,0 @@\n-x one\n-two\n", o);
	CHECK(deleted.size() == 1 && !deleted[0].Right && deleted[0].Line == 1);
	// not a hunk: nothing
	CHECK(FindInFiles::FindInPatch(L"Binary files a/x and b/x differ\n", o).empty());
}

TEST(FindInFiles_Summary) {
	CHECK_STR(FindInFiles::Summary(0, 0), L"No matches");
	CHECK_STR(FindInFiles::Summary(1, 1), L"1 match in 1 file");
	CHECK_STR(FindInFiles::Summary(12, 3), L"12 matches in 3 files");
}

// ---- File icons ----------------------------------------------------------------------------------

TEST(FileIcons_Kinds) {
	CHECK(FileIcons::Of(L"src/main.c") == FileIcon::C);
	CHECK(FileIcons::Of(L"src\\View.CPP") == FileIcon::Cpp);		// any case, either separator
	CHECK(FileIcons::Of(L"a/b.cc") == FileIcon::Cpp);
	CHECK(FileIcons::Of(L"inc/x.hpp") == FileIcon::Header);
	CHECK(FileIcons::Of(L"x.h") == FileIcon::Header);
	CHECK(FileIcons::Of(L"build.ps1") == FileIcon::Script);
	CHECK(FileIcons::Of(L"tools/run.py") == FileIcon::Script);
	CHECK(FileIcons::Of(L"App.vcxproj") == FileIcon::Xml);
	CHECK(FileIcons::Of(L"x.vcxproj.filters") == FileIcon::Xml);	// the last extension
	CHECK(FileIcons::Of(L"logo.png") == FileIcon::Binary);
	// anything else, and names without an extension, are text
	CHECK(FileIcons::Of(L"README.md") == FileIcon::Text);
	CHECK(FileIcons::Of(L"Makefile") == FileIcon::Text);
	CHECK(FileIcons::Of(L".gitignore") == FileIcon::Text);
	CHECK(FileIcons::Of(L"dir.c/notes") == FileIcon::Text);		// a dot in a folder's name isn't the file's
	// found to be binary: binary, whatever the name
	CHECK(FileIcons::Of(L"data.txt", true) == FileIcon::Binary);
	CHECK(FileIcons::Of(L"x.cpp", true) == FileIcon::Binary);
}

// ---- Patches ----------------------------------------------------------------------------------------

TEST(Patch_Entries) {
	// a changed file: git's header, then the unified diff with LF
	CHECK_STR(Patch::Entry(L"src/a.txt", L"src/a.txt", FileStatus::Modified,
		L"--- a/src/a.txt\r\n+++ b/src/a.txt\r\n@@ -1 +1 @@\r\n-x\r\n+y\r\n", false, L""),
		L"diff --git a/src/a.txt b/src/a.txt\n--- a/src/a.txt\n+++ b/src/a.txt\n@@ -1 +1 @@\n-x\n+y\n");
	// new and deleted: both sides named in the header, the mode line, /dev/null in the diff
	auto added = Patch::Entry(L"", L"n.txt", FileStatus::Added, L"--- /dev/null\r\n+++ b/n.txt\r\n@@ -0,0 +1 @@\r\n+new\r\n", false, L"");
	CHECK_STR(added, L"diff --git a/n.txt b/n.txt\nnew file mode 100644\n--- /dev/null\n+++ b/n.txt\n@@ -0,0 +1 @@\n+new\n");
	auto deleted = Patch::Entry(L"d.txt", L"", FileStatus::Deleted, L"--- a/d.txt\r\n+++ /dev/null\r\n@@ -1 +0,0 @@\r\n-old\r\n", false, L"");
	CHECK(deleted.starts_with(L"diff --git a/d.txt b/d.txt\ndeleted file mode 100644\n--- a/d.txt\n"));
	// renamed: as is, and changed too
	CHECK_STR(Patch::Entry(L"o.txt", L"n.txt", FileStatus::Renamed, L"", false, L""),
		L"diff --git a/o.txt b/n.txt\nsimilarity index 100%\nrename from o.txt\nrename to n.txt\n");
	auto renamed = Patch::Entry(L"o.txt", L"n.txt", FileStatus::Renamed, L"--- a/o.txt\r\n+++ b/n.txt\r\n@@ -1 +1 @@\r\n-a\r\n+b\r\n", false, L"");
	CHECK(renamed.starts_with(L"diff --git a/o.txt b/n.txt\nrename from o.txt\nrename to n.txt\n--- a/o.txt\n"));
	// binary: a note git apply and patch skip
	CHECK_STR(Patch::Entry(L"i.png", L"i.png", FileStatus::Modified, L"", true, L""), L"# i.png: binary, changed, not in the patch\n");
	CHECK_STR(Patch::Entry(L"", L"i.png", FileStatus::Added, L"", true, L""), L"# i.png: binary, added, not in the patch\n");
	CHECK_STR(Patch::Entry(L"i.png", L"", FileStatus::Deleted, L"", true, L""), L"# i.png: binary, deleted, not in the patch\n");
	// the same texts: nothing; not read: a note with the error's first line
	CHECK(Patch::Entry(L"s.txt", L"s.txt", FileStatus::Modified, L"", false, L"").empty());
	CHECK_STR(Patch::Entry(L"a.txt", L"a.txt", FileStatus::Modified, L"", false, L"Access is denied.\r\n\r\nmore"),
		L"# a.txt: not read: Access is denied.\n");
	// "\ No newline at end of file" lines go through as they are
	CHECK_STR(Patch::ToLf(L"-x\r\n\\ No newline at end of file\r\n"), L"-x\n\\ No newline at end of file\n");
	CHECK_STR(Patch::SideName(L"p", false), L"a/p");
	CHECK_STR(Patch::SideName(L"p", true), L"b/p");
	CHECK_STR(Patch::SideName(L"", true), L"/dev/null");
}

TEST(Patch_FileNames) {
	CHECK_STR(Patch::FileName(L"wil#674"), L"wil#674.patch");
	CHECK_STR(Patch::FileName(L"repo main...feature/x"), L"repo main...feature_x.patch");
	CHECK_STR(Patch::FileName(LR"(L\ <-> R\)"), L"L_ _-_ R_.patch");
	CHECK_STR(Patch::FileName(L"x. "), L"x.patch");
	CHECK_STR(Patch::FileName(L""), L"changes.patch");
}

// ---- The file tree --------------------------------------------------------------------------------

TEST(FileEntry_Filter) {
	FileEntry file;
	file.OldPath = L"src/OldÉtat.cpp";
	file.NewPath = L"src/net/Socket.cpp";
	CHECK(file.Matches(L""));
	CHECK(file.Matches(L"socket"));
	CHECK(file.Matches(L"NET/SOCK"));
	// a renamed file's old name counts too
	CHECK(file.Matches(L"oldétat"));
	CHECK(!file.Matches(L"socket.h"));
	FileEntry added;
	added.NewPath = L"README.md";
	CHECK(added.Matches(L"readme") && !added.Matches(L"src"));
}

TEST(Folders_IgnoreWildcards) {
	WCHAR temp[MAX_PATH];
	::GetTempPathW(MAX_PATH, temp);
	auto root = std::wstring(temp) + std::format(L"CodeDiffTests-ignore-{}", ::GetCurrentProcessId());
	std::wstring error;
	for (auto side : { L"\\L", L"\\R" })
		for (auto name : { L"\\a.cpp", L"\\app.vcxproj.user", L"\\bin\\out.txt", L"\\Binary.dat" })
			CHECK(TextDecoder::WriteFile((root + side + name).c_str(), "x", error));
	LocalFolderSource source(root + L"\\L", root + L"\\R", L"BIN; *.user");
	SourceListing listing;
	std::atomic<int> progress;
	CHECK(source.Enumerate(listing, progress, {}, error));
	std::vector<std::wstring> paths;
	for (auto& file : listing.Files)
		paths.push_back(file.GetPath());
	std::ranges::sort(paths);
	// "bin" by name ignoring case, "*.user" as a wildcard; "Binary.dat" isn't "bin"
	CHECK(paths.size() == 2 && paths[0] == L"Binary.dat" && paths[1] == L"a.cpp");
	for (auto side : { L"\\L", L"\\R" }) {
		for (auto name : { L"\\a.cpp", L"\\app.vcxproj.user", L"\\bin\\out.txt", L"\\Binary.dat" })
			::DeleteFileW((root + side + name).c_str());
		::RemoveDirectoryW((root + side + L"\\bin").c_str());
		::RemoveDirectoryW((root + side).c_str());
	}
	::RemoveDirectoryW(root.c_str());
}

// ---- Patch files ----------------------------------------------------------------------------------

static const wchar_t* GitPatch = LR"(diff --git a/src/app.cpp b/src/app.cpp
index 1111111..2222222 100644
--- a/src/app.cpp
+++ b/src/app.cpp
@@ -1,4 +1,4 @@
 int main() {
--- a removed line that looks like a header
-	return 1;
+	return 0;
 }
@@ -10,2 +10,3 @@ void f()
 a
+b
 c
\ No newline at end of file
diff --git a/new.txt b/new.txt
new file mode 100644
index 0000000..3333333
--- /dev/null
+++ b/new.txt
@@ -0,0 +1,2 @@
+one
+two
diff --git a/old.txt b/old.txt
deleted file mode 100644
index 4444444..0000000
--- a/old.txt
+++ /dev/null
@@ -1 +0,0 @@
-gone
diff --git a/docs/a b.md b/docs/c d.md
similarity index 100%
rename from docs/a b.md
rename to docs/c d.md
diff --git a/run.sh b/run.sh
old mode 100644
new mode 100755
diff --git a/logo.png b/logo.png
index 5555555..6666666 100644
GIT binary patch
literal 10
RcmZ?wbhEHbWME(b0ssI2

literal 0
HcmV?d00001

diff --git "a/tab\there.txt" "b/tab\there.txt"
index 7777777..8888888 100644
--- "a/tab\there.txt"
+++ "b/tab\there.txt"
@@ -1 +1 @@
-x
+y
)";

TEST(PatchReader_Git) {
	PatchReader::Result result;
	std::wstring error;
	CHECK(PatchReader::Parse(GitPatch, result, error));
	auto& files = result.Files;
	CHECK(files.size() == 7);
	if (files.size() != 7)
		return;
	// the "--- " line inside the hunk is a removed line, counted
	CHECK_STR(files[0].OldPath, L"src/app.cpp");
	CHECK_STR(files[0].NewPath, L"src/app.cpp");
	CHECK(files[0].Status == FileStatus::Modified && files[0].Additions == 2 && files[0].Deletions == 2 && files[0].HasHunks);
	CHECK(files[0].Text.starts_with(L"diff --git a/src/app.cpp") && files[0].Text.ends_with(L"\\ No newline at end of file\n"));
	CHECK(files[1].Status == FileStatus::Added && files[1].OldPath.empty() && files[1].NewPath == L"new.txt" && files[1].Additions == 2);
	CHECK(files[2].Status == FileStatus::Deleted && files[2].OldPath == L"old.txt" && files[2].NewPath.empty() && files[2].Deletions == 1);
	// a rename with no hunks: from rename from/to (with spaces)
	CHECK(files[3].Status == FileStatus::Renamed && files[3].OldPath == L"docs/a b.md" && files[3].NewPath == L"docs/c d.md" && !files[3].HasHunks);
	// only the mode: from the diff --git line
	CHECK(files[4].Status == FileStatus::Modified && files[4].NewPath == L"run.sh" && !files[4].HasHunks);
	CHECK(files[5].Binary && files[5].NewPath == L"logo.png" && files[5].Text.find(L"literal 0") != std::wstring::npos);
	// a quoted path
	CHECK_STR(files[6].NewPath, L"tab\there.txt");
	CHECK(result.Overview.empty());

	// a git diff that isn't a patch's first thing, and CR LF
	std::wstring crlf = L"Some notes\r\n\r\n";
	for (auto p = GitPatch; *p; p++)
		crlf += *p == L'\n' ? std::wstring(L"\r\n") : std::wstring(1, *p);
	CHECK(PatchReader::Parse(crlf, result, error) && result.Files.size() == 7 && result.Files[0].Deletions == 2);
	// only text before the files: no overview
	CHECK(result.Overview.empty());

	CHECK(!PatchReader::Parse(L"just some text\n--- not a patch\n", result, error) && !error.empty());
	CHECK(!PatchReader::Parse(L"", result, error));
}

TEST(PatchReader_Plain) {
	// diff -ruN of two folders, with "Only in" between files
	auto plain = LR"(diff -ruN old/a.c new/a.c
--- old/a.c	2024-01-01 10:00:00.000000000 +0200
+++ new/a.c	2024-01-02 10:00:00.000000000 +0200
@@ -1,3 +1,3 @@
 x
-y
+Y
 z
Only in old: junk
--- old/b.c	2024-01-01 10:00:00.000000000 +0200
+++ new/b.c	2024-01-02 10:00:00.000000000 +0200
@@ -1 +1,2 @@
 b
+c
)";
	PatchReader::Result result;
	std::wstring error;
	CHECK(PatchReader::Parse(plain, result, error));
	CHECK(result.Files.size() == 2);
	if (result.Files.size() == 2) {
		CHECK(result.Files[0].OldPath == L"a.c" && result.Files[0].NewPath == L"a.c" && result.Files[0].Status == FileStatus::Modified);
		CHECK(result.Files[1].NewPath == L"b.c" && result.Files[1].Additions == 1 && result.Files[1].Deletions == 0);
		CHECK(result.Files[0].Text.find(L"Only in") == std::wstring::npos);
	}
	// svn: Index and =====, the same folder on both sides kept
	auto svn = LR"(Index: trunk/x.c
===================================================================
--- trunk/x.c	(revision 12)
+++ trunk/x.c	(working copy)
@@ -1 +1 @@
-a
+b
)";
	CHECK(PatchReader::Parse(svn, result, error) && result.Files.size() == 1);
	if (result.Files.size() == 1)
		CHECK(result.Files[0].OldPath == L"trunk/x.c" && result.Files[0].NewPath == L"trunk/x.c" && result.Files[0].Text.starts_with(L"Index: "));
	// hg's a/ b/ without diff --git
	auto hg = L"diff -r 1 -r 2 f.py\n--- a/f.py\n+++ b/f.py\n@@ -1 +1 @@\n-a\n+b\n";
	CHECK(PatchReader::Parse(hg, result, error) && result.Files.size() == 1 && result.Files[0].NewPath == L"f.py");
}

TEST(PatchReader_Mails) {
	auto mails = LR"(From 1234567890abcdef Mon Sep 17 00:00:00 2001
From: Jane Doe <jane@example.com>
Date: Tue, 5 Mar 2024 10:00:00 +0100
Subject: [PATCH 1/2] Fix the frobnicator when the
 input is empty

The frobnicator crashed on empty input.
---
 a.txt | 2 +-
 1 file changed, 1 insertion(+), 1 deletion(-)

diff --git a/a.txt b/a.txt
index 1..2 100644
--- a/a.txt
+++ b/a.txt
@@ -1 +1 @@
-a
+b
--
2.43.0

From abcdef1234567890 Mon Sep 17 00:00:00 2001
From: Jane Doe <jane@example.com>
Date: Tue, 5 Mar 2024 10:05:00 +0100
Subject: [PATCH 2/2] Second

---
 a.txt | 2 +-

diff --git a/a.txt b/a.txt
index 2..3 100644
--- a/a.txt
+++ b/a.txt
@@ -1 +1 @@
-b
+c
--
2.43.0
)";
	PatchReader::Result result;
	std::wstring error;
	CHECK(PatchReader::Parse(mails, result, error));
	CHECK(result.Files.size() == 2);
	if (result.Files.size() == 2) {
		// the signature isn't in the file's part
		CHECK(result.Files[0].Text.ends_with(L"+b\n") && result.Files[1].Text.ends_with(L"+c\n"));
	}
	auto& o = result.Overview;
	CHECK(o.find(L"## \\[PATCH 1/2\\] Fix the frobnicator when the input is empty") != std::wstring::npos);
	CHECK(o.find(L"**From:** Jane Doe \\<jane@example.com\\>") != std::wstring::npos);
	CHECK(o.find(L"**Date:** Tue, 5 Mar 2024 10:00:00 +0100") != std::wstring::npos);
	CHECK(o.find(L"The frobnicator crashed on empty input.") != std::wstring::npos);
	CHECK(o.find(L"## \\[PATCH 2/2\\] Second") != std::wstring::npos);
	// no diffstat, no signature
	CHECK(o.find(L"1 file changed") == std::wstring::npos && o.find(L"2.43.0") == std::wstring::npos);

	// the commits, each file's, and their names for the tree ([PATCH n/m] taken off)
	CHECK(result.Commits.size() == 2);
	if (result.Commits.size() == 2 && result.Files.size() == 2) {
		CHECK_STR(result.Commits[0], L"Fix the frobnicator when the input is empty");
		CHECK(result.Files[0].Commit == 0 && result.Files[1].Commit == 1);
		CHECK_STR(PatchReader::CommitLabel(result, 1), L"2/2 Second");
		CHECK(PatchReader::CommitLabel(result, 2).empty() && PatchReader::CommitLabel(result, -1).empty());
	}

	// a cover letter (no files) isn't a commit: the others are numbered without it
	std::wstring withCover = L"From 0 Mon Sep 17 00:00:00 2001\nFrom: J <j@x>\nSubject: [PATCH 0/2] The series\n\nWhat it's for.\n-- \n2.43.0\n\n";
	withCover += mails;
	CHECK(PatchReader::Parse(withCover, result, error) && result.Files.size() == 2);
	CHECK(result.Commits.size() == 2 && result.Files[0].Commit == 0 && result.Files[1].Commit == 1);
	if (result.Commits.size() == 2)
		CHECK_STR(PatchReader::CommitLabel(result, 0), L"1/2 Fix the frobnicator when the input is empty");
	// the cover letter is still in the overview
	CHECK(result.Overview.find(L"The series") != std::wstring::npos);

	// a plain diff: no commits
	CHECK(PatchReader::Parse(L"--- a/x\n+++ b/x\n@@ -1 +1 @@\n-a\n+b\n", result, error) && result.Commits.empty() && result.Files[0].Commit == -1);
}

TEST(PatchSource_Groups) {
	WCHAR temp[MAX_PATH];
	::GetTempPathW(MAX_PATH, temp);
	auto path = std::wstring(temp) + std::format(L"CodeDiffTests-groups-{}.patch", ::GetCurrentProcessId());
	auto mail = [](int n, PCSTR subject, PCSTR line) {
		return std::format("From {0} Mon Sep 17 00:00:00 2001\nFrom: J <j@x>\nSubject: [PATCH {0}/2] {1}\n\n---\ndiff --git a/same.txt b/same.txt\n"
			"--- a/same.txt\n+++ b/same.txt\n@@ -1 +1 @@\n-{2}\n+{2}{2}\n-- \n2.43.0\n\n", n, subject, line);
		};
	std::wstring error;
	CHECK(TextDecoder::WriteFile(path.c_str(), mail(1, "First", "a") + mail(2, "Second", "b"), error));
	auto source = std::make_shared<PatchFileSource>(path);
	SourceListing listing;
	std::atomic<int> progress;
	CHECK(source->Enumerate(listing, progress, {}, error));
	// the same file twice, each under its commit, each with its own part
	CHECK(listing.Files.size() == 2);
	if (listing.Files.size() == 2) {
		CHECK_STR(listing.Files[0].Group, L"1/2 First");
		CHECK_STR(listing.Files[1].Group, L"2/2 Second");
		std::wstring first, second;
		CHECK(source->LoadPatch(listing.Files[0], first, error) && first.find(L"+aa\n") != std::wstring::npos);
		CHECK(source->LoadPatch(listing.Files[1], second, error) && second.find(L"+bb\n") != std::wstring::npos);
		// swapped: still grouped
		auto swapped = source->Swapped();
		SourceListing turned;
		CHECK(swapped->Enumerate(turned, progress, {}, error) && turned.Files.size() == 2 && turned.Files[1].Group == L"2/2 Second");
	}
	// one commit: no groups
	CHECK(TextDecoder::WriteFile(path.c_str(), mail(1, "Only", "a"), error));
	listing = {};
	CHECK(source->Enumerate(listing, progress, {}, error) && listing.Files.size() == 1 && listing.Files[0].Group.empty());
	::DeleteFileW(path.c_str());
}

TEST(PatchReader_Reverse) {
	auto part = L"diff --git a/x b/y\nsimilarity index 80%\nrename from x\nrename to y\n--- a/x\n+++ b/y\n@@ -1,4 +1,5 @@ ctx\n a\n-b\n-c\n+B\n+C\n+D\n d\n-e\n\\ No newline at end of file\n+e\n";
	auto reversed = PatchReader::Reverse(part);
	CHECK_STR(reversed, L"diff --git a/x b/y\nsimilarity index 80%\nrename from y\nrename to x\n--- b/y\n+++ a/x\n@@ -1,5 +1,4 @@ ctx\n a\n-B\n-C\n-D\n+b\n+c\n d\n-e\n+e\n\\ No newline at end of file\n");
	// twice: as it was
	CHECK_STR(PatchReader::Reverse(reversed), part);
	CHECK_STR(PatchReader::Reverse(L"new file mode 100644\n--- /dev/null\n+++ b/n\n@@ -0,0 +1 @@\n+n\n"),
		L"deleted file mode 100644\n--- b/n\n+++ /dev/null\n@@ -1 +0,0 @@\n-n\n");
}

TEST(PatchReader_Names) {
	CHECK_STR(PatchReader::Unquote(L"\"a\\tb\\303\\251.txt\""), L"a\tb\u00E9.txt");
	CHECK_STR(PatchReader::Unquote(L"\"q\\\"uote\\\\d\""), L"q\"uote\\d");
	CHECK_STR(PatchReader::Unquote(L"plain name"), L"plain name");
	CHECK(PatchReader::IsPatchFile(L"C:\\x\\fix.PATCH") && PatchReader::IsPatchFile(L"a.diff"));
	CHECK(!PatchReader::IsPatchFile(L"C:\\x.diff\\file") && !PatchReader::IsPatchFile(L"patch") && !PatchReader::IsPatchFile(L"a.patches"));
}

TEST(PatchSource_File) {
	WCHAR temp[MAX_PATH];
	::GetTempPathW(MAX_PATH, temp);
	auto path = std::wstring(temp) + std::format(L"CodeDiffTests-{}.patch", ::GetCurrentProcessId());
	std::wstring error;
	std::string utf8 = "\xEF\xBB\xBF--- a/f.txt\n+++ b/f.txt\n@@ -1 +1 @@\n-caf\xC3\xA9\n+tea\n";
	CHECK(TextDecoder::WriteFile(path.c_str(), utf8, error));
	auto source = std::make_shared<PatchFileSource>(path);
	CHECK(source->IsPatch() && !source->IsSingleFile());
	CHECK_STR(source->GetTitle(), std::format(L"CodeDiffTests-{}.patch", ::GetCurrentProcessId()));
	SourceListing listing;
	std::atomic<int> progress;
	CHECK(source->Enumerate(listing, progress, {}, error));
	CHECK(listing.Files.size() == 1);
	if (listing.Files.size() == 1) {
		auto& file = listing.Files[0];
		CHECK(file.Additions == 1 && file.Deletions == 1 && file.NewPath == L"f.txt");
		std::wstring part;
		CHECK(source->LoadPatch(file, part, error) && part.find(L"-caf\u00E9\n") != std::wstring::npos);
		DecodedText text;
		CHECK(!source->LoadText(file, false, text, {}, error));
		// swapped: the patch the other way around
		auto swapped = source->Swapped();
		CHECK(swapped->IsPatch());
		SourceListing turned;
		CHECK(swapped->Enumerate(turned, progress, {}, error) && turned.Files.size() == 1);
		if (turned.Files.size() == 1) {
			CHECK(swapped->LoadPatch(turned.Files[0], part, error));
			CHECK_STR(part, L"--- b/f.txt\n+++ a/f.txt\n@@ -1 +1 @@\n-tea\n+caf\u00E9\n");
		}
	}
	::DeleteFileW(path.c_str());
	listing = {};
	CHECK(!source->Enumerate(listing, progress, {}, error) && !error.empty());
}

TEST(FileAssociation_OpenWith) {
	// a key of the tests', never the user's Software\Classes
	auto classes = std::format(L"Software\\CodeDiffTests-{}\\Classes", ::GetCurrentProcessId());
	auto parent = classes.substr(0, classes.rfind(L'\\'));
	std::wstring exe = LR"(C:\Program Files\CodeDiff\CodeDiff.exe)";
	CHECK(!FileAssociation::IsRegistered(exe, classes.c_str()));
	CHECK(FileAssociation::Register(exe, classes.c_str()));
	CHECK(FileAssociation::IsRegistered(exe, classes.c_str()));
	// another copy of the exe: not this one's
	CHECK(!FileAssociation::IsRegistered(LR"(D:\other\CodeDiff.exe)", classes.c_str()));
	CRegKey command;
	CHECK(command.Open(HKEY_CURRENT_USER, (classes + L"\\CodeDiff.Patch\\shell\\open\\command").c_str(), KEY_READ) == ERROR_SUCCESS);
	WCHAR value[512];
	ULONG size = _countof(value);
	CHECK(command.QueryStringValue(nullptr, value, &size) == ERROR_SUCCESS);
	CHECK_STR(std::wstring(value), LR"("C:\Program Files\CodeDiff\CodeDiff.exe" "%1")");
	command.Close();
	CHECK(FileAssociation::Unregister(classes.c_str()));
	CHECK(!FileAssociation::IsRegistered(exe, classes.c_str()));
	// twice is fine
	CHECK(FileAssociation::Unregister(classes.c_str()));
	::RegDeleteTreeW(HKEY_CURRENT_USER, parent.c_str());
}

TEST(Recent_List) {
	RecentItem files{ RecentKind::Files, LR"(C:\a\x.cpp)", LR"(C:\b\x.cpp)" };
	RecentItem git{ RecentKind::Git, LR"(C:\repo)", L"HEAD", L"" };
	RecentItem github{ RecentKind::GitHub, L"https://github.com/o/r/pull/7" };
	RecentItem patch{ RecentKind::Patch, LR"(C:\p\fix.patch)" };
	CHECK_STR(patch.Serialize(), L"patch\tC:\\p\\fix.patch");
	CHECK_STR(patch.Label(), L"Patch: C:\\p\\fix.patch");
	CHECK(patch.SameAs({ RecentKind::Patch, LR"(c:\P\FIX.patch)" }) && !patch.SameAs({ RecentKind::GitHub, patch.First }));
	// round trips
	for (auto& item : { files, git, github, patch }) {
		auto back = RecentItem::Parse(item.Serialize());
		CHECK(back && back->Kind == item.Kind && back->First == item.First && back->Second == item.Second && back->Third == item.Third);
	}
	CHECK_STR(git.Serialize(), L"git\tC:\\repo\tHEAD\t");
	CHECK(!RecentItem::Parse(L"") && !RecentItem::Parse(L"files\tC:\\a") && !RecentItem::Parse(L"what\ta\tb")
		&& !RecentItem::Parse(L"github\t") && !RecentItem::Parse(L"files\t\tC:\\b"));
	// labels
	CHECK_STR(files.Label(), L"C:\\a\\x.cpp \u2194 C:\\b\\x.cpp");
	CHECK_STR(git.Label(), L"Git: C:\\repo (HEAD \u2194 working tree)");
	CHECK_STR(github.Label(), L"GitHub: o/r#7");
	RecentItem longPath{ RecentKind::Folders, LR"(C:\a very long folder name\that goes on\and on and on\src)", L"D:\\x" };
	auto label = longPath.Label(30);
	CHECK(label.find(L"...") != std::wstring::npos && label.size() < 45);

	// the latest first, no repeats (paths ignoring case), at most MaxItems
	std::vector<RecentItem> list;
	Recent::Add(list, files);
	Recent::Add(list, git);
	Recent::Add(list, { RecentKind::Files, LR"(c:\A\X.cpp)", LR"(C:\B\x.CPP)" });
	CHECK(list.size() == 2 && list[0].Kind == RecentKind::Files && list[0].First == LR"(c:\A\X.cpp)");
	// the other way around is another comparison; a git one with another head too
	Recent::Add(list, { RecentKind::Files, files.Second, files.First });
	Recent::Add(list, { RecentKind::Git, LR"(C:\repo)", L"HEAD", L"main" });
	CHECK(list.size() == 4);
	for (int i = 0; i < 20; i++)
		Recent::Add(list, { RecentKind::GitHub, std::format(L"https://github.com/o/r/pull/{}", i) });
	CHECK(list.size() == Recent::MaxItems && list[0].First == L"https://github.com/o/r/pull/19");
	// saved and loaded; bad and repeated strings dropped
	auto strings = Recent::Save(list);
	strings.insert(strings.begin() + 1, L"junk");
	strings.push_back(strings[0]);
	auto loaded = Recent::Load(strings);
	CHECK(loaded.size() == Recent::MaxItems && loaded[0].First == list[0].First && loaded[1].First == list[1].First);

	// git difftool's copies
	CHECK(Recent::IsTemporary(LR"(C:\Users\u\AppData\Local\Temp\x\a.cpp)", LR"(C:\Users\U\AppData\Local\Temp\)"));
	CHECK(Recent::IsTemporary(LR"(C:\Temp\a.cpp)", LR"(C:\Temp)"));
	CHECK(!Recent::IsTemporary(LR"(C:\Temporary\a.cpp)", LR"(C:\Temp)"));
	CHECK(!Recent::IsTemporary(LR"(C:\a.cpp)", L""));
}

TEST(GitHub_TargetUrls) {
	for (auto link : { L"https://github.com/o/r/pull/12", L"https://github.com/o/r/commit/0123456789abcdef0123456789abcdef01234567",
		L"https://github.com/o/r/compare/main...feature/x", L"https://github.com/o/r/compare/v1..v2", L"https://ghe.example.com/o/r/pull/3" }) {
		auto target = GitHubUrl::Parse(link);
		CHECK(target.has_value());
		if (!target)
			continue;
		CHECK_STR(target->ToUrl(), link);
		auto again = GitHubUrl::Parse(target->ToUrl());
		CHECK(again && again->ToString() == target->ToString());
	}
	// a short form gets the full link
	if (auto target = GitHubUrl::Parse(L"o/r#5"))
		CHECK_STR(target->ToUrl(), L"https://github.com/o/r/pull/5");
}

TEST(GitHub_WebUrls) {
	GitHubTarget target;
	target.Host = L"github.com";
	target.Owner = L"o";
	target.Repo = L"r";
	target.Number = 1;
	GitHubSource github(target, L"https://api.github.com");
	FileEntry file;
	file.OldPath = L"src/a b.cpp";
	file.NewPath = L"src/a b.cpp";
	file.OldRef = L"o/r@base1";
	file.NewRef = L"fork/r@head2";
	CHECK_STR(github.GetWebUrl(file, true), L"https://github.com/fork/r/blob/head2/src/a%20b.cpp");
	CHECK_STR(github.GetWebUrl(file, false), L"https://github.com/o/r/blob/base1/src/a%20b.cpp");
	// a deleted file: its old side
	FileEntry deleted;
	deleted.OldPath = L"gone.txt";
	deleted.OldRef = L"o/r@base1";
	deleted.NewRef = L"o/r@head2";
	CHECK_STR(github.GetWebUrl(deleted, true), L"https://github.com/o/r/blob/base1/gone.txt");
	// Enterprise: its own host
	target.Host = L"ghe.example.com";
	GitHubSource enterprise(target, L"");
	CHECK_STR(enterprise.GetWebUrl(file, true), L"https://ghe.example.com/fork/r/blob/head2/src/a%20b.cpp");
	// local sources have no page
	LocalFilePairSource pair(L"a", L"b");
	CHECK(pair.GetWebUrl(file, true).empty());
}

// ---- Strings and command lines ------------------------------------------------------------------

TEST(Strings_Urls) {
	CHECK_STR(Strings::UrlEncode(L"a b/c", "/"), L"a%20b/c");
	CHECK_STR(Strings::UrlEncode(L"\u00FC"), L"%C3%BC");
	CHECK_STR(Strings::UrlDecode(L"feature%2Fx%20y"), L"feature/x y");
	CHECK_STR(Strings::UrlDecode(L"%C3%BC"), L"\u00FC");
	CHECK_STR(Strings::FromUtf8(Strings::ToUtf8(L"h\u00E9 \u2194")), L"h\u00E9 \u2194");
}

TEST(EdgeCases) {
	// characters outside the BMP (surrogate pairs) not percent-encoded: kept whole
	CHECK_STR(Strings::UrlDecode(L"a😀b%20c"), L"a😀b c");
	CHECK_STR(Strings::UrlEncode(L"😀"), L"%F0%9F%98%80");
	// an escaped quote in a char literal, digit separators, hex
	auto h = For(L"a.cpp");
	CHECK_STR(Styles(h, LR"(char q = '\'';)"), L"TTTT.....SSSS.");
	CHECK_STR(Styles(h, L"x = 1'000 + 0x1F'FFu;"), L"....NNNNN...NNNNNNNN.");
	// a quote character inside a string isn't its end; a > in an attribute isn't the tag's
	auto xml = For(L"a.xml");
	CHECK_STR(Styles(xml, L"<a t=\"x>y\">"), L"GG.A.SSSSSG");
	// PowerShell's $env: variables
	auto pwsh = For(L"a.ps1");
	CHECK_STR(Styles(pwsh, L"$env:PATH"), L"VVVVVVVVV");
	// JSON: a key with space before the colon
	auto json = For(L"a.json");
	CHECK_STR(Styles(json, L"\"k\" : 1"), L"AAA...N");
	// a compare of refs with dots in them (tags): split at the first three dots
	auto t = GitHubUrl::Parse(L"https://github.com/o/r/compare/v1.2.3...v1.3.0");
	CHECK(t && t->ThreeDot);
	CHECK_STR(t->Base, L"v1.2.3");
	CHECK_STR(t->Head, L"v1.3.0");
	// git: an empty field (a rename of nothing) ends the list instead of crashing
	CHECK(GitSource::ParseNameStatus(Nul({ "M" }), L"b", L"h").empty());
}

TEST(ProcessRunner_Quote) {
	CHECK_STR(ProcessRunner::Quote(L"abc"), L"abc");
	CHECK_STR(ProcessRunner::Quote(L"a b"), L"\"a b\"");
	CHECK_STR(ProcessRunner::Quote(L""), L"\"\"");
	CHECK_STR(ProcessRunner::Quote(L"a\"b"), L"\"a\\\"b\"");
	// backslashes before the closing quote are doubled
	CHECK_STR(ProcessRunner::Quote(L"C:\\a b\\"), L"\"C:\\a b\\\\\"");
	// what CommandLineToArgvW reads back
	for (auto arg : { L"plain", L"with space", L"q\"uote", L"C:\\dir with\\", L"x\\\\\"y" }) {
		auto line = L"prog " + ProcessRunner::Quote(arg);
		int count = 0;
		auto argv = ::CommandLineToArgvW(line.c_str(), &count);
		CHECK(argv && count == 2);
		if (argv && count == 2)
			CHECK_STR(argv[1], arg);
		::LocalFree(argv);
	}
}

// ---- Main ---------------------------------------------------------------------------------------

int wmain() {
	for (auto test : g_tests)
		test();
	wprintf(L"\n%d checks, %d failed\n", g_checks, g_failures);
	return g_failures;
}
