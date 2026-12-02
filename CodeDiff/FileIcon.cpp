#include "pch.h"
#include "FileIcon.h"

namespace {
	struct Kind {
		PCWSTR Extension;	// with the dot, lower case
		FileIcon Icon;
	};

	const Kind s_Kinds[] = {
		{ L".c", FileIcon::C },
		{ L".cpp", FileIcon::Cpp }, { L".cc", FileIcon::Cpp }, { L".cxx", FileIcon::Cpp }, { L".c++", FileIcon::Cpp },
		{ L".ixx", FileIcon::Cpp }, { L".cppm", FileIcon::Cpp },
		{ L".h", FileIcon::Header }, { L".hpp", FileIcon::Header }, { L".hh", FileIcon::Header }, { L".hxx", FileIcon::Header },
		{ L".h++", FileIcon::Header }, { L".inl", FileIcon::Header }, { L".ipp", FileIcon::Header },
		{ L".ps1", FileIcon::Script }, { L".psm1", FileIcon::Script }, { L".psd1", FileIcon::Script },
		{ L".bat", FileIcon::Script }, { L".cmd", FileIcon::Script }, { L".sh", FileIcon::Script }, { L".bash", FileIcon::Script },
		{ L".zsh", FileIcon::Script }, { L".py", FileIcon::Script }, { L".js", FileIcon::Script }, { L".mjs", FileIcon::Script },
		{ L".cjs", FileIcon::Script }, { L".ts", FileIcon::Script }, { L".rb", FileIcon::Script }, { L".pl", FileIcon::Script },
		{ L".lua", FileIcon::Script }, { L".vbs", FileIcon::Script },
		{ L".xml", FileIcon::Xml }, { L".xaml", FileIcon::Xml }, { L".xsd", FileIcon::Xml }, { L".xsl", FileIcon::Xml },
		{ L".xslt", FileIcon::Xml }, { L".html", FileIcon::Xml }, { L".htm", FileIcon::Xml }, { L".svg", FileIcon::Xml },
		{ L".vcxproj", FileIcon::Xml }, { L".csproj", FileIcon::Xml }, { L".vbproj", FileIcon::Xml }, { L".proj", FileIcon::Xml },
		{ L".props", FileIcon::Xml }, { L".targets", FileIcon::Xml }, { L".filters", FileIcon::Xml }, { L".nuspec", FileIcon::Xml },
		{ L".resx", FileIcon::Xml }, { L".manifest", FileIcon::Xml }, { L".config", FileIcon::Xml }, { L".wxs", FileIcon::Xml },
		{ L".plist", FileIcon::Xml },
		{ L".exe", FileIcon::Binary }, { L".dll", FileIcon::Binary }, { L".sys", FileIcon::Binary }, { L".lib", FileIcon::Binary },
		{ L".obj", FileIcon::Binary }, { L".o", FileIcon::Binary }, { L".a", FileIcon::Binary }, { L".so", FileIcon::Binary },
		{ L".pdb", FileIcon::Binary }, { L".bin", FileIcon::Binary }, { L".dat", FileIcon::Binary }, { L".ico", FileIcon::Binary },
		{ L".png", FileIcon::Binary }, { L".jpg", FileIcon::Binary }, { L".jpeg", FileIcon::Binary }, { L".gif", FileIcon::Binary },
		{ L".bmp", FileIcon::Binary }, { L".webp", FileIcon::Binary }, { L".zip", FileIcon::Binary }, { L".7z", FileIcon::Binary },
		{ L".gz", FileIcon::Binary }, { L".tar", FileIcon::Binary }, { L".pdf", FileIcon::Binary }, { L".ttf", FileIcon::Binary },
		{ L".otf", FileIcon::Binary }, { L".woff", FileIcon::Binary }, { L".woff2", FileIcon::Binary },
	};
}

FileIcon FileIcons::Of(std::wstring_view path, bool binary) {
	if (binary)
		return FileIcon::Binary;
	auto slash = path.find_last_of(L"/\\");
	auto name = slash == std::wstring_view::npos ? path : path.substr(slash + 1);
	auto dot = name.find_last_of(L'.');
	if (dot == std::wstring_view::npos || dot == 0)
		return FileIcon::Text;	// a name without an extension (Makefile, .gitignore)
	auto extension = name.substr(dot);
	for (auto& kind : s_Kinds)
		if (::CompareStringOrdinal(extension.data(), (int)extension.size(), kind.Extension, -1, TRUE) == CSTR_EQUAL)
			return kind.Icon;
	return FileIcon::Text;
}
