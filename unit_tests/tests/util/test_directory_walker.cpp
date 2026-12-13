#include "pch.h"

#include "directory_walker.h"

#include <map>
#include <string>
#include <vector>

namespace {
// The contents of each directory. Names that end in a slash are directories.
std::map<std::string, std::vector<std::string>> files;
int openCount;
int maxOpenCount;

struct FakeFilesystem {
	struct Dir {
		const std::vector<std::string>* contents;
		size_t index;
	};

	struct Info {
		char fname[64];
		bool isDir;
	};

	static bool open(Dir& dir, const char* path) {
		auto it = files.find(path);
		if (it == files.end()) {
			return false;
		}

		dir = {&it->second, 0};
		openCount++;
		maxOpenCount = std::max(maxOpenCount, openCount);
		return true;
	}

	static bool read(Dir& dir, Info& info) {
		if (dir.index >= dir.contents->size()) {
			return false;
		}

		std::string name = (*dir.contents)[dir.index++];
		info.isDir = name.back() == '/';
		if (info.isDir) {
			name.pop_back();
		}

		strcpy(info.fname, name.c_str());
		return true;
	}

	static void close(Dir&) {
		openCount--;
	}

	static bool isDirectory(const Info& info) {
		return info.isDir;
	}
};

using Walker = DirectoryWalker<FakeFilesystem>;
using Paths = std::vector<std::string>;
} // namespace

class DirectoryWalkerTest : public ::testing::Test {
protected:
	void SetUp() override {
		openCount = 0;
		maxOpenCount = 0;

		files = {
				{"/", {"System Volume Information/", ".hidden", "old.mlg", "2026/", "last.mlg"}},
				{"/System Volume Information", {"secret"}},
				{"/2026", {"09/", "12/"}},
				{"/2026/09", {"29/"}},
				{"/2026/09/29", {"a.mlg", "b.mlg"}},
				{"/2026/12", {"01/", "02/"}},
				{"/2026/12/01", {}},
				{"/2026/12/02", {"c.mlg"}},
		};
	}

	Paths walk(const char* path, const char* filter = nullptr, bool relative = false) {
		Paths result;

		EXPECT_TRUE(walker.open(path, filter));

		FakeFilesystem::Info info;
		while (walker.next(info)) {
			result.push_back(relative ? walker.relativePath() : walker.fullPath());
		}

		// Everything that was opened got closed
		EXPECT_EQ(0, openCount);

		return result;
	}

	Walker walker;
};

TEST_F(DirectoryWalkerTest, DatedLogFolders) {
	EXPECT_EQ(
			(Paths{"/old.mlg", "/2026/09/29/a.mlg", "/2026/09/29/b.mlg", "/2026/12/02/c.mlg", "/last.mlg"}), walk("/"));
	EXPECT_EQ(4, maxOpenCount);
}

TEST_F(DirectoryWalkerTest, RelativePath) {
	EXPECT_EQ(
			(Paths{"old.mlg", "2026/09/29/a.mlg", "2026/09/29/b.mlg", "2026/12/02/c.mlg", "last.mlg"}),
			walk("/", nullptr, true));
	EXPECT_EQ((Paths{"09/29/a.mlg", "09/29/b.mlg", "12/02/c.mlg"}), walk("/2026", nullptr, true));
	EXPECT_EQ((Paths{"a.mlg", "b.mlg"}), walk("/2026/09/29", nullptr, true));
}

TEST_F(DirectoryWalkerTest, FilterOnlyAppliesToFirstDirectory) {
	EXPECT_EQ((Paths{"/2026/09/29/a.mlg", "/2026/09/29/b.mlg", "/2026/12/02/c.mlg"}), walk("/", "2026"));
	EXPECT_EQ((Paths{"/old.mlg", "/last.mlg"}), walk("/", "last.mlg,old.mlg"));
	// Not a partial match
	EXPECT_EQ((Paths{}), walk("/", "old,202"));
	EXPECT_EQ((Paths{}), walk("/", ""));
}

TEST_F(DirectoryWalkerTest, MissingDirectory) {
	EXPECT_FALSE(walker.open("/nope", nullptr));

	FakeFilesystem::Info info;
	EXPECT_FALSE(walker.next(info));
	EXPECT_EQ(0, openCount);
}

TEST_F(DirectoryWalkerTest, TooDeepIsSkipped) {
	// Each directory has a file, then another directory, then another file
	files.clear();
	std::string path;
	for (size_t i = 0; i < 20; i++) {
		files[path.empty() ? "/" : path] = {"first", "d/", "last"};
		path += "/d";
	}

	// Still finds everything that isn't too deep, including the files after the directory it skipped
	EXPECT_EQ(2 * Walker::maxDepth, walk("/").size());
	EXPECT_EQ(Walker::maxDepth, maxOpenCount);
}

TEST_F(DirectoryWalkerTest, TooLongIsSkipped) {
	std::string longName(60, 'x');
	files = {
			{"/", {longName + "/", "z"}},
			{"/" + longName, {longName + "/", "y"}},
			// This one's path is 122 characters: the first name still fits in 127, but the second doesn't
			{"/" + longName + "/" + longName, {"1234", "12345", "1"}},
	};

	std::string deepest = "/" + longName + "/" + longName + "/";
	EXPECT_EQ((Paths{deepest + "1234", deepest + "1", "/" + longName + "/y", "/z"}), walk("/"));
}

TEST_F(DirectoryWalkerTest, StopEarly) {
	FakeFilesystem::Info info;
	EXPECT_TRUE(walker.open("/", nullptr));
	EXPECT_TRUE(walker.next(info));
	EXPECT_TRUE(walker.next(info));
	EXPECT_EQ(4, openCount);

	walker.close();
	EXPECT_EQ(0, openCount);
	EXPECT_FALSE(walker.next(info));

	// Starting again without closing doesn't leave anything open either
	EXPECT_TRUE(walker.open("/", nullptr));
	EXPECT_TRUE(walker.next(info));
	EXPECT_EQ((Paths{"/2026/09/29/a.mlg", "/2026/09/29/b.mlg"}), walk("/2026/09/29"));
}
