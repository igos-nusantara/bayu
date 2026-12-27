// SPDX-FileCopyrightText: 2026 Reion Wong <reionwong@gmail.com>
// SPDX-License-Identifier: BSD-3-Clause

// Issue #184: compressing and extracting on NTFS (ntfs-3g) failed, because the
// finished archive or folder was moved into place with
// renameat2(RENAME_NOREPLACE), which such filesystems refuse with EINVAL.

#include "../archives.h"

#include "archivejob.h"
#include "renamenoreplace.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <cerrno>
#include <chrono>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <future>
#include <iterator>
#include <string>

#include <sys/stat.h>
#include <unistd.h>

namespace fs = std::filesystem;

namespace {

// renameat2 as ntfs-3g answers it: the RENAME_NOREPLACE flag is not supported.
int refuseFlags(int, const char *, int, const char *, unsigned int)
{
    errno = EINVAL;
    return -1;
}

// A failure of the move itself, which must be reported.
int denyAccess(int, const char *, int, const char *, unsigned int)
{
    errno = EACCES;
    return -1;
}

std::string readFile(const fs::path &path)
{
    std::ifstream in(path, std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(in), {});
}

void writeFile(const fs::path &path, const std::string &content)
{
    std::ofstream(path, std::ios::binary) << content;
}

struct Result {
    bool success = false;
    std::string error;
};

Result runJob(ArchiveJob::Operation operation, std::vector<std::string> inputs, const std::string &output)
{
    std::promise<Result> promise;
    ArchiveJob job(operation, std::move(inputs), output);
    job.onCompleted = [&](bool success, bool, const std::string &error, const std::string &) {
        promise.set_value({success, error});
    };
    auto future = promise.get_future();
    job.start();
    if (future.wait_for(std::chrono::seconds(30)) != std::future_status::ready)
        return {false, "timed out"};
    return future.get();
}

class ArchiveJobTest : public ::testing::Test
{
protected:
    void SetUp() override
    {
        root = fs::temp_directory_path()
            / ("bayu-archivejob-" + std::to_string(::getpid()) + "-"
               + ::testing::UnitTest::GetInstance()->current_test_info()->name());
        fs::remove_all(root);
        fs::create_directories(root);
    }

    void TearDown() override
    {
        fileops::setRenameAt2ForTesting(nullptr);
        std::error_code ignored;
        fs::remove_all(root, ignored);
    }

    // No temporary files or folders may be left behind.
    bool onlyEntries(const std::vector<std::string> &names) const
    {
        size_t count = 0;
        for (const auto &entry : fs::directory_iterator(root)) {
            ++count;
            if (std::find(names.begin(), names.end(), entry.path().filename().string()) == names.end())
                return false;
        }
        return count == names.size();
    }

    fs::path root;
};

TEST_F(ArchiveJobTest, RenameFallsBackWhenNoReplaceIsUnsupported)
{
    fileops::setRenameAt2ForTesting(&refuseFlags);

    writeFile(root / "file", "data");
    EXPECT_EQ(fileops::renameNoReplace(root / "file", root / "moved"), 0);
    EXPECT_EQ(readFile(root / "moved"), "data");
    EXPECT_FALSE(fs::exists(root / "file"));

    fs::create_directory(root / "folder");
    EXPECT_EQ(fileops::renameNoReplace(root / "folder", root / "moved-folder"), 0);
    EXPECT_TRUE(fs::is_directory(root / "moved-folder"));
    EXPECT_FALSE(fs::exists(root / "folder"));
}

TEST_F(ArchiveJobTest, RenameFallbackNeverReplaces)
{
    fileops::setRenameAt2ForTesting(&refuseFlags);

    writeFile(root / "file", "new");
    writeFile(root / "existing", "old");
    EXPECT_EQ(fileops::renameNoReplace(root / "file", root / "existing"), EEXIST);
    EXPECT_EQ(readFile(root / "existing"), "old");
    EXPECT_EQ(readFile(root / "file"), "new");

    fs::create_directory(root / "folder");
    fs::create_directory(root / "existing-folder");
    EXPECT_EQ(fileops::renameNoReplace(root / "folder", root / "existing-folder"), EEXIST);
    EXPECT_TRUE(fs::is_directory(root / "folder"));
}

TEST_F(ArchiveJobTest, CompressAndExtractWithoutNoReplaceSupport)
{
    fileops::setRenameAt2ForTesting(&refuseFlags);

    fs::create_directories(root / "docs" / "sub");
    writeFile(root / "docs" / "a.txt", "alpha");
    writeFile(root / "docs" / "sub" / "b.txt", "beta");

    const Result compressed = runJob(ArchiveJob::Compress, {(root / "docs").string()}, (root / "docs.zip").string());
    ASSERT_TRUE(compressed.success) << compressed.error;
    ASSERT_TRUE(fs::is_regular_file(root / "docs.zip"));

    const Result extracted = runJob(ArchiveJob::Extract, {(root / "docs.zip").string()}, (root / "out").string());
    ASSERT_TRUE(extracted.success) << extracted.error;
    EXPECT_EQ(readFile(root / "out" / "docs" / "a.txt"), "alpha");
    EXPECT_EQ(readFile(root / "out" / "docs" / "sub" / "b.txt"), "beta");
    EXPECT_TRUE(onlyEntries({"docs", "docs.zip", "out"}));
}

TEST_F(ArchiveJobTest, ExtractSingleCompressedFileWithoutNoReplaceSupport)
{
    fileops::setRenameAt2ForTesting(&refuseFlags);

    // A gzip stream of one file goes through the single-file path.
    struct archive *writer = archive_write_new();
    archive_write_add_filter_gzip(writer);
    archive_write_set_format_raw(writer);
    ASSERT_EQ(archive_write_open_filename(writer, (root / "note.txt.gz").c_str()), ARCHIVE_OK);
    struct archive_entry *entry = archive_entry_new();
    archive_entry_set_pathname(entry, "note.txt");
    archive_entry_set_filetype(entry, AE_IFREG);
    archive_entry_set_size(entry, 5);
    ASSERT_EQ(archive_write_header(writer, entry), ARCHIVE_OK);
    ASSERT_EQ(archive_write_data(writer, "hello", 5), 5);
    archive_entry_free(entry);
    ASSERT_EQ(archive_write_close(writer), ARCHIVE_OK);
    archive_write_free(writer);

    const Result extracted = runJob(ArchiveJob::Extract, {(root / "note.txt.gz").string()}, (root / "note.txt").string());
    ASSERT_TRUE(extracted.success) << extracted.error;
    EXPECT_EQ(readFile(root / "note.txt"), "hello");
    EXPECT_TRUE(onlyEntries({"note.txt.gz", "note.txt"}));
}

TEST_F(ArchiveJobTest, RealMoveFailureIsReportedWithItsCause)
{
    fileops::setRenameAt2ForTesting(&denyAccess);

    writeFile(root / "a.txt", "alpha");
    const Result compressed = runJob(ArchiveJob::Compress, {(root / "a.txt").string()}, (root / "a.zip").string());
    EXPECT_FALSE(compressed.success);
    EXPECT_NE(compressed.error.find(std::strerror(EACCES)), std::string::npos) << compressed.error;
    EXPECT_TRUE(onlyEntries({"a.txt"}));
}

TEST_F(ArchiveJobTest, ExtractNeverReplacesAnExistingFolder)
{
    fileops::setRenameAt2ForTesting(&refuseFlags);

    ASSERT_TRUE(fmtest::writeArchive((root / "in.zip").string(), "zip", {{"x.txt", "x"}}));
    fs::create_directory(root / "out");
    writeFile(root / "out" / "keep.txt", "keep");

    const Result extracted = runJob(ArchiveJob::Extract, {(root / "in.zip").string()}, (root / "out").string());
    EXPECT_FALSE(extracted.success);
    EXPECT_EQ(readFile(root / "out" / "keep.txt"), "keep");
    EXPECT_FALSE(fs::exists(root / "out" / "x.txt"));
    EXPECT_TRUE(onlyEntries({"in.zip", "out"}));
}

} // namespace
