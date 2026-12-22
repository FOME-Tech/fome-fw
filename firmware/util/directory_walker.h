/**
 * @file directory_walker.h
 */

#pragma once

#include <stddef.h>
#include <string.h>

#include "efilib.h"

/**
 * Finds every file in a directory and the directories inside it.
 *
 * This is a loop with one shared path buffer, not a function that calls itself, so that nested directories
 * don't use any more stack. The object itself is fairly large, so don't put it on the stack.
 *
 * TFilesystem provides:
 *  - Dir: an open directory
 *  - Info: what's read from a directory, with the name in fname
 *  - static bool open(Dir&, const char* path)
 *  - static bool read(Dir&, Info&): false if there's nothing more to read
 *  - static void close(Dir&)
 *  - static bool isDirectory(const Info&)
 */
template <typename TFilesystem>
class DirectoryWalker {
public:
	using Dir = typename TFilesystem::Dir;
	using Info = typename TFilesystem::Info;

	// How many nested directories can be open, including the first. Logs need 4: /YYYY/MM/DD
	static constexpr size_t maxDepth = 8;

	/**
	 * @param path The directory to start from
	 * @param nameFilter Comma separated list of which files and directories to include, or nullptr for all of
	 * them. Only applies to what's directly in the first directory: everything inside a selected directory is
	 * included. Must stay valid until the walk is done.
	 * @returns false if the directory couldn't be opened
	 */
	bool open(const char* path, const char* nameFilter) {
		close();

		size_t length = strlen(path);
		if (length >= sizeof(m_path) || !TFilesystem::open(m_dirs[0], path)) {
			return false;
		}

		memcpy(m_path, path, length + 1);

		// "/" becomes "", so that a slash and a name can always be added to a directory's path
		if (length > 0 && m_path[length - 1] == '/') {
			length--;
		}

		m_dirPathLength[0] = length;
		m_depth = 1;
		m_nameFilter = nameFilter;

		return true;
	}

	/**
	 * Find the next file. Returns false if there are no more.
	 *
	 * Anything that's nested too deep, or has a path that's too long, is skipped.
	 */
	bool next(Info& info) {
		while (m_depth > 0) {
			Dir& dir = m_dirs[m_depth - 1];

			if (!TFilesystem::read(dir, info)) {
				// Done with this directory, carry on with the one it's in
				TFilesystem::close(dir);
				m_depth--;
				continue;
			}

			if (info.fname[0] == '.' || strEqualCaseInsensitive(info.fname, "System Volume Information")) {
				continue;
			}

			if (m_depth == 1 && m_nameFilter && !isNameInList(info.fname, m_nameFilter)) {
				continue;
			}

			size_t dirLength = m_dirPathLength[m_depth - 1];
			size_t nameLength = strlen(info.fname);
			size_t pathLength = dirLength + 1 + nameLength;

			if (pathLength >= sizeof(m_path)) {
				continue;
			}

			m_path[dirLength] = '/';
			memcpy(m_path + dirLength + 1, info.fname, nameLength + 1);

			if (!TFilesystem::isDirectory(info)) {
				return true;
			}

			if (m_depth < maxDepth && TFilesystem::open(m_dirs[m_depth], m_path)) {
				m_dirPathLength[m_depth] = pathLength;
				m_depth++;
			}
		}

		return false;
	}

	// Only needed to stop before next() returns false
	void close() {
		while (m_depth > 0) {
			m_depth--;
			TFilesystem::close(m_dirs[m_depth]);
		}
	}

	// Full path of the last file found
	const char* fullPath() const {
		return m_path;
	}

	// Path of the last file found, relative to the first directory
	const char* relativePath() const {
		return m_path + m_dirPathLength[0] + 1;
	}

private:
	static bool isNameInList(const char* name, const char* list) {
		size_t nameLen = strlen(name);
		const char* p = list;
		while (*p) {
			const char* comma = strchr(p, ',');
			size_t segLen = comma ? (size_t)(comma - p) : strlen(p);
			if (segLen == nameLen && strncmp(p, name, segLen) == 0) {
				return true;
			}
			p += segLen;
			if (*p == ',') {
				p++;
			}
		}
		return false;
	}

	Dir m_dirs[maxDepth];
	// Length of each open directory's path (without a trailing slash) at the start of m_path
	size_t m_dirPathLength[maxDepth] = {};
	// How many directories are open
	size_t m_depth = 0;

	char m_path[128] = {};

	const char* m_nameFilter = nullptr;
};
