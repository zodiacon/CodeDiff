# CodeDiff

A fast native Windows diff viewer for code. It compares two files, two folders, the changes in a local git repository, and GitHub pull requests, commits and comparisons. For pull requests, you can read the review comments and post new ones from the app.

Built with C++20 and WTL. It uses the `DiffView`, `TreeListView` and `MarkdownView` controls from [wtlhelper](https://github.com/zodiacon/wtlhelper).

## Features

- **What it compares**
  - two files, side by side or unified
  - two folders: the changed files in a tree, with identical files optional
  - git changes: the working tree against `HEAD`, or any two refs
  - GitHub: a pull request with its overview and conversation, a commit, or a compare between two refs
  - patch files (`.diff`, `.patch`): git's, `diff -u`'s, svn's, and `git format-patch` mails with their messages
- **The diff**
  - the changed words within each line are marked
  - unchanged runs fold to 3 or 10 lines of context, or none fold
  - options to ignore whitespace and case
  - an overview strip of every change beside the scroll bar
  - syntax highlighting for common languages, and for the code blocks in Markdown files
  - dark mode and high contrast
- **Moving around**
  - next and previous change, file and comment
  - find in the diff (and in a pull request's overview), with every match shaded
  - find in files: every line with a match in the comparison's files, listed under the diff
  - a filter box over the file tree
- **Merging**
  - copy a change to the other side, undo it, then save the files
- **Patches**
  - save or copy a unified diff of one file or of the whole comparison
- **Pull request reviews**
  - read review threads under their lines
  - reply to threads, add single comments, or collect comments into a review and submit it as Comment, Approve or Request changes

## Usage

Open a comparison from the **File** menu, drop two files or folders on the window, or use the command line:

```
CodeDiff <left file> <right file>
CodeDiff <left folder> <right folder>
CodeDiff --git <repository folder> [base [head]]
CodeDiff <GitHub link>
CodeDiff <patch file>
CodeDiff <file or folder>
```

With `--git`, the base defaults to `HEAD` and leaving out the head compares against the working tree. Given a single file or folder, CodeDiff asks for the other one.

**File → Recent Comparisons** reopens the last ten comparisons of any kind. Files in the temp folder, such as git difftool's copies, aren't added.

**Options → General…** sets the diff's font and tab size, and the folders and files that folder comparisons leave out (names separated by `;`, with `*` and `?` as wildcards).

### Patch files

Open a `.diff` or `.patch` file with **File → Open Patch…**, on the command line, or by dropping it on the window. Each file in the patch is listed in the tree. Since a patch has only its hunks, the lines between them show as "N lines not in the patch". For `git format-patch` output, the Overview shows each mail's subject, author, date and message. Swap Sides turns the patch around. Save Patch for All Files writes the parts as they were.

To open patch files from Explorer, check **Options → General… → List CodeDiff in Explorer's "Open with"**. That adds CodeDiff to the Open with menu for `.diff` and `.patch` files. Windows lets only you make it the default app, so choose "Always" there if you want that.

### GitHub links

GitHub links can take any of these forms:

```
https://github.com/owner/repo/pull/123
https://github.com/owner/repo/pull/123/commits/<sha>
https://github.com/owner/repo/commit/<sha>
https://github.com/owner/repo/compare/<base>...<head>
owner/repo#123
owner/repo@<sha>
```

GitHub Enterprise links work the same way, with the API at `https://<host>/api/v3`.

#### Sign-in

Public repositories need no sign-in, but GitHub limits anonymous requests to 60 an hour. Private repositories, posting comments and higher rate limits need a token. CodeDiff looks for one in this order:

1. A token saved in **Options → GitHub…**. It's stored in Windows Credential Manager as `CodeDiff:<host>`.
2. The GitHub CLI's token (`gh auth token`), if `gh` is installed and signed in.

To post comments, the token needs write access to pull requests.

### Find in Files

**Edit → Find in Files…** (Ctrl+Shift+F) looks in the files the tree shows, so the filter box narrows it. The lines with a match are listed under the diff as each file is read: Enter or a double click goes to one, F4 and Shift+F4 step through them, and Esc or the × closes the list. It can look on the new side, the old side, or both. With both, an old line is listed only where it changed, so an unchanged line shows once. For GitHub, each file's two sides are downloaded once per listing, so a second search doesn't use the rate limit again.

### Keyboard

| Keys | Action |
|---|---|
| Ctrl+O / Ctrl+Shift+O | Compare files / folders |
| Ctrl+G / Ctrl+Shift+G | Open from GitHub / compare git changes |
| Ctrl+Shift+P | Open a patch file |
| F5 | Reload |
| F7 / Shift+F7 | Next / previous change |
| F8 / Shift+F8 | Next / previous file |
| Ctrl+F7 / Ctrl+Shift+F7 | Next / previous comment |
| F6 | Switch between the panes |
| Ctrl+F, F3, Shift+F3 | Find, find next, find previous |
| Ctrl+Shift+F, F4, Shift+F4 | Find in files, next result, previous result |
| Ctrl+E | Filter the file tree |
| Ctrl+Shift+W | Ignore whitespace changes |
| Alt+Right / Alt+Left | Copy the change to the right / left |
| Ctrl+Z | Undo a copied change |
| Ctrl+S | Save the changed files |
| Ctrl+Shift+S | Save a patch of the current file |
| Ctrl+C / Ctrl+Shift+C | Copy the selection / the unified diff |
| Ctrl+Shift+M | Add a review comment at the caret |
| Ctrl+Shift+R | Submit the review |
| Ctrl+W | Close the tab |

Right-click a file in the tree to open either side, show it in Explorer, open it on GitHub, or copy its path.

## Using it as git's diff tool

To make CodeDiff git's diff tool, add this to your git config (adjust the path):

```
git config --global difftool.codediff.cmd "\"C:/Tools/CodeDiff.exe\" \"$LOCAL\" \"$REMOTE\""
git config --global diff.tool codediff
```

Then:

- `git difftool` compares the changed files one at a time.
- `git difftool --dir-diff` shows all of them in one folder comparison.

You can also compare a repository's changes without leaving CodeDiff, with `CodeDiff --git .` or **File → Compare Git Changes…**.

## Building

**Requirements:**

- Visual Studio 2026 with the C++ desktop workload (toolset v145)
- [vcpkg](https://vcpkg.io) with Visual Studio integration (`vcpkg integrate install`)
- `nlohmann-json` for the static triplet: `vcpkg install nlohmann-json:x64-windows-static`

**Steps:**

```
git clone --recursive https://github.com/zodiacon/CodeDiff.git
```

Open `CodeDiff.sln` and build `x64`. The output is `x64\<Configuration>\CodeDiff.exe`, a single executable with no runtime dependencies.

The unit tests are in `CodeDiffTests`. Run `x64\<Configuration>\CodeDiffTests.exe`: it prints each test and returns non-zero if any check fails.

## License

MIT. See [LICENSE.txt](LICENSE.txt).
