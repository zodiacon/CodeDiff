#include "pch.h"
#include "SyntaxHighlighter.h"
#include <unordered_set>

//
// The languages
//

struct StringDef {
	std::wstring_view Open, Close;
	wchar_t Escape{ 0 };		// 0: none
	bool MultiLine{ false };	// can run past the line's end
	bool Doubled{ false };		// the close twice is one in the string ("" in C# verbatim, '' in SQL)
	bool CharLiteral{ false };	// only if it closes soon: 'a' or '\n', not a Rust lifetime ('a)
};

struct BlockDef {
	std::wstring_view Open, Close;
};

struct LanguageDef {
	enum class Mode { Code, Markup, Markdown };

	PCWSTR Name{ L"" };
	PCWSTR Extensions{ L"" };	// ";.cpp;.h;" and whole names: ";cmakelists.txt;"
	PCWSTR Aliases{ L"" };		// other names in a Markdown code block, besides Name and the extensions: ";golang;"
	Mode Kind{ Mode::Code };
	std::vector<std::wstring_view> LineComments;
	std::vector<BlockDef> BlockComments;
	std::vector<StringDef> Strings;		// longer opening sequences first
	PCWSTR KeywordList{ L"" }, TypeList{ L"" };
	bool CaseInsensitive{ false };
	bool Preprocessor{ false };			// # directives at the line's start
	bool RawStrings{ false };			// C++ R"delim(...)delim"
	bool DollarVariables{ false };		// $name, ${name}
	bool PercentVariables{ false };		// %name%, %%i, %~dp0, !name! (batch)
	bool Annotations{ false };			// @name (Java annotations, Python decorators)
	bool KeysBeforeColon{ false };		// "key": and key: (JSON, YAML)
	bool DashWords{ false };			// -eq, Get-Item (PowerShell)
	bool DollarInIdentifiers{ false };	// JavaScript
	bool BatchRules{ false };			// REM and :: comments, :labels

	// built from the lists (lowercase if CaseInsensitive)
	std::unordered_set<std::wstring> Keywords, Types;
};

namespace {
	std::unordered_set<std::wstring> Words(PCWSTR list, bool lower) {
		std::unordered_set<std::wstring> words;
		std::wstring_view text(list);
		size_t start = 0;
		while (start < text.size()) {
			auto end = text.find(L' ', start);
			if (end == std::wstring_view::npos)
				end = text.size();
			if (end > start) {
				std::wstring word(text.substr(start, end - start));
				if (lower)
					std::transform(word.begin(), word.end(), word.begin(), towlower);
				words.insert(std::move(word));
			}
			start = end + 1;
		}
		return words;
	}

	const StringDef DoubleQuoted{ L"\"", L"\"", L'\\' };
	const StringDef SingleQuoted{ L"'", L"'", L'\\' };
	const StringDef CharQuoted{ L"'", L"'", L'\\', false, false, true };
	const BlockDef SlashStar{ L"/*", L"*/" };

	PCWSTR CppKeywords = L"alignas alignof and asm auto break case catch class co_await co_return co_yield concept const consteval "
		L"constexpr constinit const_cast continue decltype default delete do dynamic_cast else enum explicit export extern false "
		L"final for friend goto if import inline module mutable namespace new noexcept not nullptr operator or override private "
		L"protected public register reinterpret_cast requires return sizeof static static_assert static_cast struct switch "
		L"template this thread_local throw true try typedef typeid typename union using virtual volatile while xor "
		L"__declspec __cdecl __stdcall __fastcall __forceinline __inline __try __except __finally __leave __uuidof NULL TRUE FALSE";
	PCWSTR CppTypes = L"bool char char8_t char16_t char32_t double float int long short signed unsigned void wchar_t size_t "
		L"ptrdiff_t int8_t int16_t int32_t int64_t uint8_t uint16_t uint32_t uint64_t intptr_t uintptr_t __int8 __int16 __int32 "
		L"__int64 std BOOL BOOLEAN BYTE WORD DWORD DWORD64 DWORD_PTR QWORD ULONG ULONG64 ULONG_PTR ULONGLONG LONG LONG64 LONG_PTR "
		L"LONGLONG UINT UINT_PTR INT INT_PTR SHORT USHORT UCHAR CHAR WCHAR TCHAR HANDLE HWND HINSTANCE HMODULE HRESULT NTSTATUS "
		L"LPARAM WPARAM LRESULT PVOID LPVOID LPCVOID PCSTR PSTR LPSTR LPCSTR PCWSTR PWSTR LPWSTR LPCWSTR LPTSTR LPCTSTR SIZE_T "
		L"PULONG PDWORD PBYTE PUCHAR GUID REFIID REFCLSID";
	PCWSTR CSharpKeywords = L"abstract as base break case catch checked class const continue default delegate do else enum "
		L"event explicit extern false finally fixed for foreach goto if implicit in interface internal is lock namespace new null "
		L"operator out override params private protected public readonly ref return sealed sizeof stackalloc static struct switch "
		L"this throw true try typeof unchecked unsafe using virtual volatile while add async await by descending equals from get "
		L"global group init into join let nameof notnull on orderby partial record remove required select set unmanaged value "
		L"when where with yield file scoped";
	PCWSTR CSharpTypes = L"bool byte char decimal double float int long object sbyte short string uint ulong ushort void nint "
		L"nuint dynamic var";
	PCWSTR JavaKeywords = L"abstract assert break case catch class const continue default do else enum extends final finally "
		L"for goto if implements import instanceof interface native new package private protected public return static strictfp "
		L"super switch synchronized this throw throws transient try volatile while true false null var record sealed permits yield "
		L"fun val when object companion data internal open lateinit";
	PCWSTR JavaTypes = L"boolean byte char double float int long short void String Object Integer Long Boolean Int Unit Any";
	PCWSTR JsKeywords = L"break case catch class const continue debugger default delete do else export extends false finally "
		L"for function if import in instanceof let new null return super switch this throw true try typeof var void while with "
		L"yield async await of static get set undefined NaN Infinity from as abstract declare enum implements interface keyof "
		L"module namespace private protected public readonly type is infer satisfies override";
	PCWSTR JsTypes = L"any boolean number string object symbol unknown never bigint Array Promise Map Set Record";
	PCWSTR GoKeywords = L"break case chan const continue default defer else fallthrough for func go goto if import interface "
		L"map package range return select struct switch type var true false nil iota";
	PCWSTR GoTypes = L"bool byte complex64 complex128 error float32 float64 int int8 int16 int32 int64 rune string uint uint8 "
		L"uint16 uint32 uint64 uintptr any";
	PCWSTR RustKeywords = L"as async await break const continue crate dyn else enum extern false fn for if impl in let loop "
		L"match mod move mut pub ref return self Self static struct super trait true type unsafe use where while macro_rules";
	PCWSTR RustTypes = L"bool char f32 f64 i8 i16 i32 i64 i128 isize str u8 u16 u32 u64 u128 usize String Vec Option Result Box";
	PCWSTR PythonKeywords = L"False None True and as assert async await break class continue def del elif else except finally "
		L"for from global if import in is lambda nonlocal not or pass raise return try while with yield match case self cls";
	PCWSTR PythonTypes = L"int float str bool list dict set tuple bytes bytearray object type complex frozenset";
	PCWSTR PowerShellKeywords = L"begin break catch class continue data define do dynamicparam else elseif end enum exit filter "
		L"finally for foreach from function hidden if in param process return static switch throw trap try until using var while "
		L"workflow -eq -ne -gt -ge -lt -le -like -notlike -match -notmatch -contains -notcontains -in -notin -and -or -not -xor "
		L"-is -isnot -as -replace -ireplace -creplace -split -join -f -band -bor -bxor -bnot -ceq -cne -ieq -ine";
	PCWSTR ShellKeywords = L"if then else elif fi case esac for while until do done in function return exit local export "
		L"readonly declare echo shift break continue source set unset true false printf read cd test";
	PCWSTR CMakeKeywords = L"if else elseif endif foreach endforeach while endwhile function endfunction macro endmacro set unset "
		L"option project add_executable add_library add_custom_command add_custom_target add_definitions add_compile_options "
		L"add_dependencies target_link_libraries target_include_directories target_compile_definitions target_compile_options "
		L"target_compile_features target_sources target_link_options find_package find_library find_path find_program include "
		L"include_directories link_directories add_subdirectory install message return cmake_minimum_required cmake_policy list "
		L"string file get_filename_component configure_file set_target_properties set_property get_property enable_testing "
		L"add_test break continue";
	PCWSTR YamlKeywords = L"true false null yes no on off ~";
	PCWSTR JsonKeywords = L"true false null";
	PCWSTR SqlKeywords = L"select from where insert into values update set delete create table alter drop index view join inner "
		L"left right outer full cross on as and or not null is in exists between like group by order having union all distinct "
		L"top limit offset case when then else end begin commit rollback transaction primary key foreign references default "
		L"declare exec execute procedure proc function returns return if while with go use database schema constraint unique "
		L"check identity cascade asc desc";
	PCWSTR SqlTypes = L"int bigint smallint tinyint bit varchar nvarchar char nchar text ntext datetime datetime2 date time "
		L"decimal numeric float real money uniqueidentifier varbinary binary xml";
	PCWSTR BatchKeywords = L"echo set if else goto call exit for in do not exist defined errorlevel equ neq lss leq gtr geq "
		L"setlocal endlocal enabledelayedexpansion enableextensions disabledelayedexpansion pushd popd cd chdir shift start title "
		L"pause cls copy xcopy del erase move mkdir md rmdir rd type nul ren rename where";

	LanguageDef CLike(PCWSTR name, PCWSTR extensions, PCWSTR keywords, PCWSTR types) {
		LanguageDef language;
		language.Name = name;
		language.Extensions = extensions;
		language.LineComments = { L"//" };
		language.BlockComments = { SlashStar };
		language.Strings = { DoubleQuoted, CharQuoted };
		language.KeywordList = keywords;
		language.TypeList = types;
		return language;
	}

	std::vector<LanguageDef> MakeLanguages() {
		std::vector<LanguageDef> list;

		auto cpp = CLike(L"C++", L";.c;.h;.cpp;.cc;.cxx;.c++;.hpp;.hh;.hxx;.h++;.inl;.ipp;.ixx;.cppm;.tlh;.tli;.rc;.rc2;.idl;.odl;.cu;.cuh;.hlsl;",
			CppKeywords, CppTypes);
		cpp.Preprocessor = true;
		cpp.RawStrings = true;
		list.push_back(std::move(cpp));

		auto cs = CLike(L"C#", L";.cs;.csx;", CSharpKeywords, CSharpTypes);
		cs.Strings = {
			{ L"\"\"\"", L"\"\"\"", 0, true },		// raw string literals
			{ L"$@\"", L"\"", 0, true, true },
			{ L"@$\"", L"\"", 0, true, true },
			{ L"@\"", L"\"", 0, true, true },		// verbatim
			{ L"$\"", L"\"", L'\\' },
			DoubleQuoted, CharQuoted,
		};
		cs.Preprocessor = true;
		cs.Aliases = L";csharp;";
		list.push_back(std::move(cs));

		auto java = CLike(L"Java", L";.java;.kt;.kts;.groovy;.gradle;.scala;", JavaKeywords, JavaTypes);
		java.Strings.insert(java.Strings.begin(), { L"\"\"\"", L"\"\"\"", L'\\', true });
		java.Annotations = true;
		java.Aliases = L";kotlin;";
		list.push_back(std::move(java));

		auto js = CLike(L"JavaScript", L";.js;.mjs;.cjs;.jsx;.ts;.mts;.cts;.tsx;", JsKeywords, JsTypes);
		js.Strings = { DoubleQuoted, SingleQuoted, { L"`", L"`", L'\\', true } };
		js.DollarInIdentifiers = true;
		js.Annotations = true;
		js.Aliases = L";typescript;node;";
		list.push_back(std::move(js));

		auto go = CLike(L"Go", L";.go;", GoKeywords, GoTypes);
		go.Aliases = L";golang;";
		go.Strings = { DoubleQuoted, CharQuoted, { L"`", L"`", 0, true } };
		list.push_back(std::move(go));

		auto rust = CLike(L"Rust", L";.rs;", RustKeywords, RustTypes);
		rust.Strings = { { L"\"", L"\"", L'\\', true }, CharQuoted };
		list.push_back(std::move(rust));

		auto css = CLike(L"CSS", L";.css;.scss;.less;", L"important", L"");
		css.Strings = { DoubleQuoted, SingleQuoted };
		list.push_back(std::move(css));

		LanguageDef python;
		python.Name = L"Python";
		python.Extensions = L";.py;.pyw;.pyi;";
		python.Aliases = L";python3;";
		python.LineComments = { L"#" };
		python.Strings = { { L"\"\"\"", L"\"\"\"", L'\\', true }, { L"'''", L"'''", L'\\', true }, DoubleQuoted, SingleQuoted };
		python.KeywordList = PythonKeywords;
		python.TypeList = PythonTypes;
		python.Annotations = true;
		list.push_back(std::move(python));

		LanguageDef ps;
		ps.Name = L"PowerShell";
		ps.Extensions = L";.ps1;.psm1;.psd1;";
		ps.Aliases = L";pwsh;";
		ps.LineComments = { L"#" };
		ps.BlockComments = { { L"<#", L"#>" } };
		ps.Strings = { { L"@\"", L"\"@", 0, true }, { L"@'", L"'@", 0, true }, { L"\"", L"\"", L'`', true }, { L"'", L"'", 0, true, true } };
		ps.KeywordList = PowerShellKeywords;
		ps.CaseInsensitive = true;
		ps.DollarVariables = true;
		ps.DashWords = true;
		list.push_back(std::move(ps));

		LanguageDef shell;
		shell.Name = L"Shell";
		shell.Extensions = L";.sh;.bash;.zsh;.ksh;";
		shell.Aliases = L";shellscript;";
		shell.LineComments = { L"#" };
		shell.Strings = { { L"\"", L"\"", L'\\', true }, { L"'", L"'", 0, true } };
		shell.KeywordList = ShellKeywords;
		shell.DollarVariables = true;
		list.push_back(std::move(shell));

		LanguageDef batch;
		batch.Name = L"Batch";
		batch.Extensions = L";.bat;.cmd;";
		batch.Aliases = L";dosbatch;";
		batch.Strings = { DoubleQuoted };
		batch.Strings[0].Escape = 0;
		batch.KeywordList = BatchKeywords;
		batch.CaseInsensitive = true;
		batch.PercentVariables = true;
		batch.BatchRules = true;
		list.push_back(std::move(batch));

		LanguageDef cmake;
		cmake.Name = L"CMake";
		cmake.Extensions = L";.cmake;cmakelists.txt;";
		cmake.LineComments = { L"#" };
		cmake.Strings = { { L"\"", L"\"", L'\\', true } };
		cmake.KeywordList = CMakeKeywords;
		cmake.CaseInsensitive = true;
		cmake.DollarVariables = true;
		list.push_back(std::move(cmake));

		LanguageDef yaml;
		yaml.Name = L"YAML";
		yaml.Extensions = L";.yml;.yaml;";
		yaml.LineComments = { L"#" };
		yaml.Strings = { DoubleQuoted, { L"'", L"'", 0, false, true } };
		yaml.KeywordList = YamlKeywords;
		yaml.CaseInsensitive = true;
		yaml.KeysBeforeColon = true;
		list.push_back(std::move(yaml));

		LanguageDef json;
		json.Name = L"JSON";
		json.Extensions = L";.json;.jsonc;.json5;.babelrc;.eslintrc;";
		json.LineComments = { L"//" };
		json.BlockComments = { SlashStar };
		json.Strings = { DoubleQuoted };
		json.KeywordList = JsonKeywords;
		json.KeysBeforeColon = true;
		list.push_back(std::move(json));

		LanguageDef sql;
		sql.Name = L"SQL";
		sql.Extensions = L";.sql;";
		sql.Aliases = L";tsql;";
		sql.LineComments = { L"--" };
		sql.BlockComments = { SlashStar };
		sql.Strings = { { L"'", L"'", 0, true, true } };
		sql.KeywordList = SqlKeywords;
		sql.TypeList = SqlTypes;
		sql.CaseInsensitive = true;
		list.push_back(std::move(sql));

		LanguageDef markup;
		markup.Name = L"XML";
		markup.Extensions = L";.xml;.xaml;.axaml;.html;.htm;.xhtml;.svg;.vcxproj;.csproj;.vbproj;.fsproj;.vcproj;.props;.targets;"
			L".filters;.nuspec;.manifest;.config;.resx;.wxs;.wxi;.xsd;.xsl;.xslt;.plist;.appxmanifest;.ruleset;.natvis;";
		markup.Kind = LanguageDef::Mode::Markup;
		list.push_back(std::move(markup));

		LanguageDef markdown;
		markdown.Name = L"Markdown";
		markdown.Extensions = L";.md;.markdown;.mdown;.mkd;";
		markdown.Kind = LanguageDef::Mode::Markdown;
		list.push_back(std::move(markdown));

		for (auto& language : list) {
			language.Keywords = Words(language.KeywordList, language.CaseInsensitive);
			language.Types = Words(language.TypeList, language.CaseInsensitive);
		}
		return list;
	}

	std::vector<LanguageDef> const& Languages() {
		static const std::vector<LanguageDef> languages = MakeLanguages();
		return languages;
	}

	//
	// States: the kind in the low byte, an index in the next (which comment or string), a raw string's delimiter id above;
	// in a Markdown code block, the fence's index is all above the kind
	//

	enum StateKind : uint32_t {
		Normal,
		InBlockComment,
		InString,
		InRawString,
		InTag,			// markup: between < and >
		InMarkupComment,
		InCData,
		InAttributeValue,	// markup: index 0 "..." 1 '...'
		InFence,		// Markdown: in a fenced code block
	};

	uint32_t MakeState(StateKind kind, uint32_t index = 0, uint32_t extra = 0) {
		return kind | (index << 8) | (extra << 16);
	}
	StateKind KindOf(uint32_t state) {
		return static_cast<StateKind>(state & 0xFF);
	}
	uint32_t IndexOf(uint32_t state) {
		return (state >> 8) & 0xFF;
	}
	uint32_t ExtraOf(uint32_t state) {
		return state >> 16;
	}

	bool StartsWith(std::wstring_view line, size_t at, std::wstring_view what, bool ignoreCase = false) {
		if (at + what.size() > line.size())
			return false;
		if (!ignoreCase)
			return line.compare(at, what.size(), what) == 0;
		return ::_wcsnicmp(line.data() + at, what.data(), what.size()) == 0;
	}

	bool IsIdentifierStart(wchar_t c) {
		return iswalpha(c) || c == L'_' || c > 0x7F;
	}
	bool IsIdentifierChar(wchar_t c) {
		return iswalnum(c) || c == L'_' || c > 0x7F;
	}

	// the end (past the close) of a string from 'from' (after its open); false if it runs past the line
	bool FindStringEnd(std::wstring_view line, size_t from, StringDef const& string, size_t& end) {
		for (size_t i = from; i < line.size();) {
			if (string.Escape && line[i] == string.Escape) {
				i += 2;
				continue;
			}
			if (StartsWith(line, i, string.Close)) {
				if (string.Doubled && StartsWith(line, i + string.Close.size(), string.Close)) {
					i += string.Close.size() * 2;
					continue;
				}
				end = i + string.Close.size();
				return true;
			}
			i++;
		}
		return false;
	}

	// collects a line's spans; adjacent ones of a style become one
	struct SpanWriter {
		std::vector<DFVSTYLESPAN>& Spans;

		void Add(size_t start, size_t end, SyntaxStyle style) {
			if (end <= start)
				return;
			if (!Spans.empty()) {
				auto& last = Spans.back();
				if (last.style == (UINT)style && last.start + last.length == start) {
					last.length += end - start;
					return;
				}
			}
			Spans.push_back({ start, end - start, (UINT)style });
		}
	};

	size_t SkipSpaces(std::wstring_view line, size_t i) {
		while (i < line.size() && iswspace(line[i]))
			i++;
		return i;
	}

	// how many of a character are at 'from'
	size_t RunLength(std::wstring_view line, size_t from) {
		auto end = line.find_first_not_of(line[from], from);
		return (end == std::wstring_view::npos ? line.size() : end) - from;
	}

	// a list item's marker and the space after it (- * + 1. 1)) at 'from': its length; 0: none
	size_t ListMarkerLength(std::wstring_view line, size_t from) {
		auto i = from;
		if (line[i] == L'-' || line[i] == L'*' || line[i] == L'+') {
			i++;
		}
		else {
			while (i < line.size() && i - from < 9 && line[i] >= L'0' && line[i] <= L'9')
				i++;
			if (i == from || i == line.size() || (line[i] != L'.' && line[i] != L')'))
				return 0;
			i++;
		}
		return i < line.size() && (line[i] == L' ' || line[i] == L'\t') ? i + 1 - from : 0;
	}
}

//
// SyntaxHighlighter
//

LanguageDef const* SyntaxHighlighter::FindLanguage(std::wstring_view path) {
	auto slash = path.find_last_of(L"\\/");
	std::wstring name(slash == std::wstring_view::npos ? path : path.substr(slash + 1));
	std::transform(name.begin(), name.end(), name.begin(), towlower);
	auto dot = name.rfind(L'.');
	auto extension = dot == std::wstring::npos ? std::wstring() : name.substr(dot);
	for (auto& language : Languages()) {
		std::wstring_view list(language.Extensions);
		if (list.find(L";" + name + L";") != std::wstring_view::npos)
			return &language;
		if (!extension.empty() && list.find(L";" + extension + L";") != std::wstring_view::npos)
			return &language;
	}
	return nullptr;
}

LanguageDef const* SyntaxHighlighter::FindFenceLanguage(std::wstring_view info) {
	// cpp, C++, {.cpp .numberLines}, cpp{1,3}, rust,ignore, cpp:file.cpp
	auto start = info.find_first_not_of(L" \t{.");
	if (start == std::wstring_view::npos)
		return nullptr;
	info = info.substr(start);
	std::wstring name(info.substr(0, info.find_first_of(L" \t{},:")));
	std::transform(name.begin(), name.end(), name.begin(), towlower);
	if (name.empty())
		return nullptr;
	for (auto& language : Languages()) {
		// Markdown in Markdown is left plain
		if (language.Kind == LanguageDef::Mode::Markdown)
			continue;
		if (::_wcsicmp(language.Name, name.c_str()) == 0
			|| std::wstring_view(language.Extensions).find(L";." + name + L";") != std::wstring_view::npos
			|| std::wstring_view(language.Aliases).find(L";" + name + L";") != std::wstring_view::npos)
			return &language;
	}
	return nullptr;
}

PCWSTR SyntaxHighlighter::GetName(LanguageDef const* language) {
	return language ? language->Name : L"";
}

std::vector<DFVSTYLE> SyntaxHighlighter::GetPalette(bool dark) {
	// VS Code's Light+ and Dark+
	auto style = [](COLORREF text, UINT flags = 0) {
		return DFVSTYLE{ text, CLR_NONE, flags };
		};
	std::vector<DFVSTYLE> palette((size_t)SyntaxStyle::_Count);
	auto set = [&](SyntaxStyle s, DFVSTYLE value) { palette[(size_t)s] = value; };
	if (dark) {
		set(SyntaxStyle::Keyword, style(RGB(86, 156, 214)));
		set(SyntaxStyle::Type, style(RGB(78, 201, 176)));
		set(SyntaxStyle::Comment, style(RGB(106, 153, 85)));
		set(SyntaxStyle::String, style(RGB(206, 145, 120)));
		set(SyntaxStyle::Number, style(RGB(181, 206, 168)));
		set(SyntaxStyle::Preprocessor, style(RGB(197, 134, 192)));
		set(SyntaxStyle::Tag, style(RGB(86, 156, 214)));
		set(SyntaxStyle::Attribute, style(RGB(156, 220, 254)));
		set(SyntaxStyle::Variable, style(RGB(156, 220, 254)));
	}
	else {
		set(SyntaxStyle::Keyword, style(RGB(0, 0, 255)));
		set(SyntaxStyle::Type, style(RGB(38, 127, 153)));
		set(SyntaxStyle::Comment, style(RGB(0, 128, 0)));
		set(SyntaxStyle::String, style(RGB(163, 21, 21)));
		set(SyntaxStyle::Number, style(RGB(9, 134, 88)));
		set(SyntaxStyle::Preprocessor, style(RGB(175, 0, 219)));
		set(SyntaxStyle::Tag, style(RGB(128, 0, 0)));
		set(SyntaxStyle::Attribute, style(RGB(229, 0, 0)));
		set(SyntaxStyle::Variable, style(RGB(0, 16, 128)));
	}
	return palette;
}

SyntaxHighlighter::SyntaxHighlighter(LanguageDef const* language) : m_Language(language) {
	ATLASSERT(language);
}

std::vector<uint32_t> SyntaxHighlighter::ComputeStates(std::wstring_view text) {
	std::vector<uint32_t> states;
	std::vector<DFVSTYLESPAN> spans;
	uint32_t state = Normal;
	size_t i = 0;
	// as DfLines splits: \r\n, \n or \r; no line after a last line break
	while (i < text.size()) {
		auto end = text.find_first_of(L"\r\n", i);
		auto line = text.substr(i, end == std::wstring_view::npos ? std::wstring_view::npos : end - i);
		states.push_back(state);
		state = Tokenize(line, state, spans);
		if (end == std::wstring_view::npos)
			break;
		i = end + (text[end] == L'\r' && end + 1 < text.size() && text[end + 1] == L'\n' ? 2 : 1);
	}
	return states;
}

uint32_t SyntaxHighlighter::Tokenize(std::wstring_view line, uint32_t state, std::vector<DFVSTYLESPAN>& spans) {
	spans.clear();
	return TokenizeAs(*m_Language, line, state, spans);
}

uint32_t SyntaxHighlighter::TokenizeAs(LanguageDef const& language, std::wstring_view line, uint32_t state, std::vector<DFVSTYLESPAN>& spans) {
	switch (language.Kind) {
		case LanguageDef::Mode::Markup: return TokenizeMarkup(line, state, spans);
		case LanguageDef::Mode::Markdown: return TokenizeMarkdown(line, state, spans);
		default: return TokenizeCode(language, line, state, spans);
	}
}

uint32_t SyntaxHighlighter::InternFence(Fence const& fence) {
	auto it = std::find(m_Fences.begin(), m_Fences.end(), fence);
	auto index = (uint32_t)(it - m_Fences.begin());
	if (it == m_Fences.end())
		m_Fences.push_back(fence);
	return InFence | (index << 8);
}

uint16_t SyntaxHighlighter::InternDelimiter(std::wstring const& delimiter) {
	auto it = std::find(m_Delimiters.begin(), m_Delimiters.end(), delimiter);
	if (it != m_Delimiters.end())
		return (uint16_t)(it - m_Delimiters.begin());
	if (m_Delimiters.size() >= 0xFFFF)
		return 0;
	m_Delimiters.push_back(delimiter);
	return (uint16_t)(m_Delimiters.size() - 1);
}

uint32_t SyntaxHighlighter::TokenizeCode(LanguageDef const& lang, std::wstring_view line, uint32_t state, std::vector<DFVSTYLESPAN>& spans) {
	SpanWriter out{ spans };
	size_t n = line.size(), i = 0;

	// what the line before left open
	switch (KindOf(state)) {
		case InBlockComment:
		{
			auto& block = lang.BlockComments[IndexOf(state)];
			auto end = line.find(block.Close);
			if (end == std::wstring_view::npos) {
				out.Add(0, n, SyntaxStyle::Comment);
				return state;
			}
			i = end + block.Close.size();
			out.Add(0, i, SyntaxStyle::Comment);
			break;
		}
		case InString:
		{
			size_t end;
			if (!FindStringEnd(line, 0, lang.Strings[IndexOf(state)], end)) {
				out.Add(0, n, SyntaxStyle::String);
				return state;
			}
			out.Add(0, end, SyntaxStyle::String);
			i = end;
			break;
		}
		case InRawString:
		{
			auto id = ExtraOf(state);
			std::wstring close = id < m_Delimiters.size() ? m_Delimiters[id] : std::wstring(L")\"");
			auto end = line.find(close);
			if (end == std::wstring_view::npos) {
				out.Add(0, n, SyntaxStyle::String);
				return state;
			}
			i = end + close.size();
			out.Add(0, i, SyntaxStyle::String);
			break;
		}
		default:
			break;
	}

	auto first = SkipSpaces(line, 0);
	if (lang.BatchRules && i == 0 && first < n) {
		// REM and :: comments, :labels
		if (StartsWith(line, first, L"::") || (StartsWith(line, first, L"rem", true) && (first + 3 == n || iswspace(line[first + 3])))) {
			out.Add(first, n, SyntaxStyle::Comment);
			return Normal;
		}
		if (line[first] == L':') {
			out.Add(first, n, SyntaxStyle::Keyword);
			return Normal;
		}
	}

	while (i < n) {
		auto c = line[i];
		if (iswspace(c)) {
			i++;
			continue;
		}

		bool matched = false;
		for (auto& comment : lang.LineComments) {
			if (StartsWith(line, i, comment)) {
				out.Add(i, n, SyntaxStyle::Comment);
				return Normal;
			}
		}
		for (uint32_t k = 0; k < lang.BlockComments.size(); k++) {
			auto& block = lang.BlockComments[k];
			if (!StartsWith(line, i, block.Open))
				continue;
			auto end = line.find(block.Close, i + block.Open.size());
			if (end == std::wstring_view::npos) {
				out.Add(i, n, SyntaxStyle::Comment);
				return MakeState(InBlockComment, k);
			}
			out.Add(i, end + block.Close.size(), SyntaxStyle::Comment);
			i = end + block.Close.size();
			matched = true;
			break;
		}
		if (matched)
			continue;

		// #include <file>, #define, #pragma
		if (lang.Preprocessor && c == L'#' && i == first) {
			auto j = SkipSpaces(line, i + 1);
			auto word = j;
			while (j < n && IsIdentifierChar(line[j]))
				j++;
			out.Add(i, j, SyntaxStyle::Preprocessor);
			auto directive = line.substr(word, j - word);
			i = j;
			if (directive == L"include" || directive == L"import") {
				auto k = SkipSpaces(line, i);
				if (k < n && line[k] == L'<') {
					auto close = line.find(L'>', k);
					auto end = close == std::wstring_view::npos ? n : close + 1;
					out.Add(k, end, SyntaxStyle::String);
					i = end;
				}
			}
			continue;
		}

		for (uint32_t k = 0; k < lang.Strings.size(); k++) {
			auto& string = lang.Strings[k];
			if (!StartsWith(line, i, string.Open))
				continue;
			size_t end;
			bool closed = FindStringEnd(line, i + string.Open.size(), string, end);
			// 'a' or '\x41', not a lifetime or an apostrophe
			if (string.CharLiteral && (!closed || end - i > 12))
				continue;
			if (!closed) {
				out.Add(i, n, SyntaxStyle::String);
				return string.MultiLine ? MakeState(InString, k) : Normal;
			}
			// "key": in JSON
			auto style = SyntaxStyle::String;
			if (lang.KeysBeforeColon) {
				auto next = SkipSpaces(line, end);
				if (next < n && line[next] == L':')
					style = SyntaxStyle::Attribute;
			}
			out.Add(i, end, style);
			i = end;
			matched = true;
			break;
		}
		if (matched)
			continue;

		if (iswdigit(c) || (c == L'.' && i + 1 < n && iswdigit(line[i + 1]))) {
			auto j = i + 1;
			while (j < n && (iswalnum(line[j]) || line[j] == L'_' || line[j] == L'.' || line[j] == L'\'')) {
				// 1e-5, 0x1p+3
				if ((line[j] == L'e' || line[j] == L'E' || line[j] == L'p' || line[j] == L'P') && j + 1 < n && (line[j + 1] == L'+' || line[j + 1] == L'-'))
					j += 2;
				else
					j++;
			}
			out.Add(i, j, SyntaxStyle::Number);
			i = j;
			continue;
		}

		if (lang.DollarVariables && c == L'$' && i + 1 < n) {
			auto j = i + 1;
			if (line[j] == L'{') {
				auto close = line.find(L'}', j);
				j = close == std::wstring_view::npos ? n : close + 1;
			}
			else {
				// $name, $env:PATH, $_, $1
				while (j < n && (IsIdentifierChar(line[j]) || line[j] == L':' || line[j] == L'?'))
					j++;
			}
			if (j > i + 1) {
				out.Add(i, j, SyntaxStyle::Variable);
				i = j;
				continue;
			}
		}

		if (lang.PercentVariables && (c == L'%' || c == L'!')) {
			auto j = i + 1;
			if (c == L'%' && j < n && line[j] == L'%') {
				// %%i
				j++;
				if (j < n && IsIdentifierChar(line[j]))
					j++;
			}
			else if (c == L'%' && j < n && (line[j] == L'~' || iswdigit(line[j]))) {
				// %1, %~dp0
				while (j < n && (iswalpha(line[j]) || line[j] == L'~') && !iswdigit(line[j]))
					j++;
				if (j < n && iswdigit(line[j]))
					j++;
			}
			else {
				auto close = line.find(c, j);
				if (close != std::wstring_view::npos && close > j && close - j < 64)
					j = close + 1;
			}
			if (j > i + 1) {
				out.Add(i, j, SyntaxStyle::Variable);
				i = j;
				continue;
			}
		}

		if (lang.Annotations && c == L'@' && i + 1 < n && IsIdentifierStart(line[i + 1])) {
			auto j = i + 1;
			while (j < n && (IsIdentifierChar(line[j]) || line[j] == L'.'))
				j++;
			out.Add(i, j, SyntaxStyle::Preprocessor);
			i = j;
			continue;
		}

		bool dashWord = lang.DashWords && c == L'-' && i + 1 < n && iswalpha(line[i + 1]) && (i == 0 || !IsIdentifierChar(line[i - 1]));
		if (IsIdentifierStart(c) || dashWord || (lang.DollarInIdentifiers && c == L'$')) {
			auto j = i + 1;
			while (j < n && (IsIdentifierChar(line[j]) || (lang.DollarInIdentifiers && line[j] == L'$') || (lang.DashWords && line[j] == L'-' && !dashWord)))
				j++;
			auto word = line.substr(i, j - i);

			// u8R"x(...)x"
			if (lang.RawStrings && j < n && line[j] == L'"' && word.back() == L'R' && (word == L"R" || word == L"u8R" || word == L"uR" || word == L"UR" || word == L"LR")) {
				auto paren = line.find(L'(', j + 1);
				if (paren != std::wstring_view::npos && paren - j <= 17) {
					auto close = L")" + std::wstring(line.substr(j + 1, paren - j - 1)) + L"\"";
					auto end = line.find(close, paren + 1);
					if (end == std::wstring_view::npos) {
						out.Add(i, n, SyntaxStyle::String);
						return MakeState(InRawString, 0, InternDelimiter(close));
					}
					out.Add(i, end + close.size(), SyntaxStyle::String);
					i = end + close.size();
					continue;
				}
			}

			std::wstring key(word);
			if (lang.CaseInsensitive)
				std::transform(key.begin(), key.end(), key.begin(), towlower);
			if (lang.KeysBeforeColon) {
				auto next = SkipSpaces(line, j);
				if (next < n && line[next] == L':' && (next + 1 == n || iswspace(line[next + 1]))) {
					out.Add(i, j, SyntaxStyle::Attribute);
					i = j;
					continue;
				}
			}
			if (lang.Keywords.contains(key))
				out.Add(i, j, SyntaxStyle::Keyword);
			else if (lang.Types.contains(key))
				out.Add(i, j, SyntaxStyle::Type);
			i = j;
			continue;
		}
		i++;
	}
	return Normal;
}

uint32_t SyntaxHighlighter::TokenizeMarkup(std::wstring_view line, uint32_t state, std::vector<DFVSTYLESPAN>& spans) {
	SpanWriter out{ spans };
	size_t n = line.size(), i = 0;
	auto kind = KindOf(state);

	auto isNameChar = [](wchar_t c) {
		return IsIdentifierChar(c) || c == L':' || c == L'-' || c == L'.';
		};

	while (i < n) {
		switch (kind) {
			case InMarkupComment:
			case InCData:
			{
				std::wstring_view close = kind == InMarkupComment ? L"-->" : L"]]>";
				auto end = line.find(close, i);
				auto style = kind == InMarkupComment ? SyntaxStyle::Comment : SyntaxStyle::String;
				if (end == std::wstring_view::npos) {
					out.Add(i, n, style);
					return MakeState(kind);
				}
				out.Add(i, end + close.size(), style);
				i = end + close.size();
				kind = Normal;
				break;
			}
			case InAttributeValue:
			{
				wchar_t quote = IndexOf(state) ? L'\'' : L'"';
				auto end = line.find(quote, i);
				if (end == std::wstring_view::npos) {
					out.Add(i, n, SyntaxStyle::String);
					return MakeState(InAttributeValue, IndexOf(state));
				}
				out.Add(i, end + 1, SyntaxStyle::String);
				i = end + 1;
				kind = InTag;
				break;
			}
			case InTag:
			{
				auto c = line[i];
				if (iswspace(c)) {
					i++;
				}
				else if (c == L'>' || StartsWith(line, i, L"/>") || StartsWith(line, i, L"?>")) {
					auto length = c == L'>' ? 1 : 2;
					out.Add(i, i + length, SyntaxStyle::Tag);
					i += length;
					kind = Normal;
				}
				else if (c == L'"' || c == L'\'') {
					auto end = line.find(c, i + 1);
					if (end == std::wstring_view::npos) {
						out.Add(i, n, SyntaxStyle::String);
						return MakeState(InAttributeValue, c == L'\'' ? 1 : 0);
					}
					out.Add(i, end + 1, SyntaxStyle::String);
					i = end + 1;
				}
				else if (isNameChar(c)) {
					auto j = i;
					while (j < n && isNameChar(line[j]))
						j++;
					out.Add(i, j, SyntaxStyle::Attribute);
					i = j;
				}
				else {
					i++;	// =
				}
				break;
			}
			default:
			{
				auto c = line[i];
				if (c == L'<') {
					if (StartsWith(line, i, L"<!--")) {
						kind = InMarkupComment;
						out.Add(i, i + 4, SyntaxStyle::Comment);
						i += 4;
					}
					else if (StartsWith(line, i, L"<![CDATA[")) {
						kind = InCData;
						out.Add(i, i + 9, SyntaxStyle::Preprocessor);
						i += 9;
					}
					else {
						// <name, </name, <?xml, <!DOCTYPE
						auto j = i + 1;
						bool declaration = j < n && (line[j] == L'?' || line[j] == L'!');
						if (j < n && (line[j] == L'/' || declaration))
							j++;
						out.Add(i, j, SyntaxStyle::Tag);
						auto name = j;
						while (j < n && isNameChar(line[j]))
							j++;
						out.Add(name, j, declaration ? SyntaxStyle::Preprocessor : SyntaxStyle::Tag);
						i = j;
						kind = InTag;
					}
				}
				else if (c == L'&') {
					// &amp; &#x41;
					auto end = line.find(L';', i);
					if (end != std::wstring_view::npos && end - i < 12) {
						out.Add(i, end + 1, SyntaxStyle::Number);
						i = end + 1;
					}
					else {
						i++;
					}
				}
				else {
					auto next = line.find_first_of(L"<&", i);
					i = next == std::wstring_view::npos ? n : next;
				}
				break;
			}
		}
	}
	return MakeState(kind == InAttributeValue ? InTag : kind);
}

uint32_t SyntaxHighlighter::TokenizeMarkdown(std::wstring_view line, uint32_t state, std::vector<DFVSTYLESPAN>& spans) {
	SpanWriter out{ spans };
	size_t n = line.size();

	if (KindOf(state) == InFence && (state >> 8) < m_Fences.size()) {
		auto fence = m_Fences[state >> 8];	// a copy: the vector can grow
		// past the block quote's markers; without them the quote has ended, and the block with it
		size_t start = 0, quotes = 0;
		while (quotes < fence.Quotes) {
			auto i = SkipSpaces(line, start);
			if (i == n || line[i] != L'>')
				break;
			start = i + 1;
			quotes++;
		}
		if (quotes == fence.Quotes) {
			auto i = SkipSpaces(line, start);
			if (i < n && line[i] == fence.Char && i - start <= fence.Indent + 3) {
				auto length = RunLength(line, i);
				if (length >= fence.Length && SkipSpaces(line, i + length) == n) {
					out.Add(i, i + length, SyntaxStyle::Preprocessor);
					return Normal;
				}
			}
			if (!fence.Language)
				return state;
			fence.State = TokenizeAs(*fence.Language, line.substr(start), fence.State, spans);
			for (auto& span : spans)
				span.start += start;
			return InternFence(fence);
		}
	}

	// the block quotes and list items the line's text is in
	size_t i = 0, block = 0, quotes = 0, quoteEnd = 0;
	for (;;) {
		i = SkipSpaces(line, block);
		if (i == n)
			return Normal;
		if (line[i] == L'>') {
			block = quoteEnd = i + 1;
			quotes++;
		}
		else if (auto marker = ListMarkerLength(line, i)) {
			block = i + marker;
		}
		else {
			break;
		}
	}

	// ```cpp or ~~~cpp, however indented (as it is in a nested list)
	if (line[i] == L'`' || line[i] == L'~') {
		auto length = RunLength(line, i);
		auto info = line.substr(i + length);
		// ```x``` is inline code
		if (length >= 3 && (line[i] == L'~' || info.find(L'`') == std::wstring_view::npos)) {
			out.Add(i, n, SyntaxStyle::Preprocessor);
			return InternFence({ line[i], length, i - quoteEnd, quotes, FindFenceLanguage(info), Normal });
		}
	}

	// # heading (indented more it's code)
	if (line[i] == L'#' && i - block < 4) {
		auto end = i + RunLength(line, i);
		if (end - i <= 6 && (end == n || iswspace(line[end]))) {
			out.Add(i, n, SyntaxStyle::Keyword);
			return Normal;
		}
	}

	// `inline code`: closed by as many backticks as opened it
	while (i < n) {
		if (line[i] == L'\\') {
			i += 2;
			continue;
		}
		if (line[i] != L'`') {
			i++;
			continue;
		}
		auto length = RunLength(line, i);
		auto next = i + length;
		for (auto j = line.find(L'`', next); j != std::wstring_view::npos; j = line.find(L'`', j)) {
			auto close = RunLength(line, j);
			j += close;
			if (close == length) {
				out.Add(i, j, SyntaxStyle::String);
				next = j;
				break;
			}
		}
		i = next;
	}
	return Normal;
}
