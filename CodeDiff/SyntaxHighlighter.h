#pragma once

// Syntax highlighting for the diff (DiffView asks for a line's spans, DFVN_GETLINESTYLE): a table-driven tokenizer
// per language, picked by the file's extension or name. A line's tokens depend on how the lines before it ended (in a
// block comment, a multi-line string, an XML tag), so the text is scanned once for each line's start state
// (ComputeStates); a line is then tokenized from its state alone. Markdown's fenced code blocks are tokenized as the
// language they name (```cpp).

enum class SyntaxStyle : UINT {
	Keyword,
	Type,
	Comment,
	String,
	Number,
	Preprocessor,	// #include, decorators and annotations, XML declarations
	Tag,			// XML/HTML element names and brackets
	Attribute,		// XML/HTML attributes, JSON/YAML keys
	Variable,		// $var, %var%, ${var}
	_Count
};

struct LanguageDef;

class SyntaxHighlighter {
public:
	// the language of a file (by its extension or name); nullptr: none known
	static LanguageDef const* FindLanguage(std::wstring_view path);
	static PCWSTR GetName(LanguageDef const* language);
	// the palette, indexed by SyntaxStyle
	static std::vector<DFVSTYLE> GetPalette(bool dark);

	explicit SyntaxHighlighter(LanguageDef const* language);

	LanguageDef const* GetLanguage() const {
		return m_Language;
	}
	// each line's start state (lines split as DiffView splits them: \r\n, \n or \r)
	std::vector<uint32_t> ComputeStates(std::wstring_view text);
	// a line's spans from its start state; returns the state the next line starts in
	uint32_t Tokenize(std::wstring_view line, uint32_t state, std::vector<DFVSTYLESPAN>& spans);

private:
	// a Markdown code block that's open at a line's end
	struct Fence {
		wchar_t Char;					// ` or ~
		size_t Length;					// the closing fence is at least as long
		size_t Indent;					// before the opening one, a list item's marker included
		size_t Quotes;					// the > markers it's in
		LanguageDef const* Language;	// nullptr: none named, or not known
		uint32_t State;					// the language's

		bool operator==(Fence const&) const = default;
	};

	// a fence's language, from what follows its opening
	static LanguageDef const* FindFenceLanguage(std::wstring_view info);

	uint32_t TokenizeAs(LanguageDef const& language, std::wstring_view line, uint32_t state, std::vector<DFVSTYLESPAN>& spans);
	uint32_t TokenizeCode(LanguageDef const& lang, std::wstring_view line, uint32_t state, std::vector<DFVSTYLESPAN>& spans);
	uint32_t TokenizeMarkup(std::wstring_view line, uint32_t state, std::vector<DFVSTYLESPAN>& spans);
	uint32_t TokenizeMarkdown(std::wstring_view line, uint32_t state, std::vector<DFVSTYLESPAN>& spans);
	uint32_t InternFence(Fence const& fence);
	uint16_t InternDelimiter(std::wstring const& delimiter);

	LanguageDef const* m_Language;
	std::vector<std::wstring> m_Delimiters;	// C++ raw strings' closing sequences, by the id in a state
	std::vector<Fence> m_Fences;			// by the index in a state
};
