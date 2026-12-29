// Copyright (c) 2019-2022 The Bitcoin Core developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include <clientversion.h>
#include <common/args.h>
#include <flatfile.h>
#include <streams.h>
#include <test/util/random.h>
#include <test/util/setup_common.h>

#include <algorithm>
#include <cstddef>
#include <vector>

#include <boost/test/unit_test.hpp>

BOOST_FIXTURE_TEST_SUITE(flatfile_tests, BasicTestingSetup)

BOOST_AUTO_TEST_CASE(flatfile_filename)
{
    const auto data_dir = m_args.GetDataDirBase();

    FlatFilePos pos(456, 789);

    FlatFileSeq seq1(data_dir, "a", 16 * 1024);
    BOOST_CHECK_EQUAL(seq1.FileName(pos), data_dir / "a00456.dat");

    FlatFileSeq seq2(data_dir / "a", "b", 16 * 1024);
    BOOST_CHECK_EQUAL(seq2.FileName(pos), data_dir / "a" / "b00456.dat");

    // Check default constructor IsNull
    assert(FlatFilePos{}.IsNull());
}

BOOST_AUTO_TEST_CASE(flatfile_open)
{
    const auto data_dir = m_args.GetDataDirBase();
    FlatFileSeq seq(data_dir, "a", 16 * 1024);

    std::string line1("A purely peer-to-peer version of electronic cash would allow online "
                      "payments to be sent directly from one party to another without going "
                      "through a financial institution.");
    std::string line2("Digital signatures provide part of the solution, but the main benefits are "
                      "lost if a trusted third party is still required to prevent double-spending.");

    size_t pos1 = 0;
    size_t pos2 = pos1 + GetSerializeSize(line1);

    // Write first line to file.
    {
        AutoFile file{seq.Open(FlatFilePos(0, pos1))};
        file << LIMITED_STRING(line1, 256);
    }

    // Attempt to append to file opened in read-only mode.
    {
        AutoFile file{seq.Open(FlatFilePos(0, pos2), true)};
        BOOST_CHECK_THROW(file << LIMITED_STRING(line2, 256), std::ios_base::failure);
    }

    // Append second line to file.
    {
        AutoFile file{seq.Open(FlatFilePos(0, pos2))};
        file << LIMITED_STRING(line2, 256);
    }

    // Read text from file in read-only mode.
    {
        std::string text;
        AutoFile file{seq.Open(FlatFilePos(0, pos1), true)};

        file >> LIMITED_STRING(text, 256);
        BOOST_CHECK_EQUAL(text, line1);

        file >> LIMITED_STRING(text, 256);
        BOOST_CHECK_EQUAL(text, line2);
    }

    // Read text from file with position offset.
    {
        std::string text;
        AutoFile file{seq.Open(FlatFilePos(0, pos2))};

        file >> LIMITED_STRING(text, 256);
        BOOST_CHECK_EQUAL(text, line2);
    }

    // Ensure another file in the sequence has no data.
    {
        std::string text;
        AutoFile file{seq.Open(FlatFilePos(1, pos2))};
        BOOST_CHECK_THROW(file >> LIMITED_STRING(text, 256), std::ios_base::failure);
    }
}

BOOST_AUTO_TEST_CASE(flatfile_allocate)
{
    const auto data_dir = m_args.GetDataDirBase();
    FlatFileSeq seq(data_dir, "a", 100);

    bool out_of_space;

    BOOST_CHECK_EQUAL(seq.Allocate(FlatFilePos(0, 0), 1, out_of_space), 100U);
    BOOST_CHECK_EQUAL(fs::file_size(seq.FileName(FlatFilePos(0, 0))), 100U);
    BOOST_CHECK(!out_of_space);

    BOOST_CHECK_EQUAL(seq.Allocate(FlatFilePos(0, 99), 1, out_of_space), 0U);
    BOOST_CHECK_EQUAL(fs::file_size(seq.FileName(FlatFilePos(0, 99))), 100U);
    BOOST_CHECK(!out_of_space);

    BOOST_CHECK_EQUAL(seq.Allocate(FlatFilePos(0, 99), 2, out_of_space), 101U);
    BOOST_CHECK_EQUAL(fs::file_size(seq.FileName(FlatFilePos(0, 99))), 200U);
    BOOST_CHECK(!out_of_space);
}

BOOST_AUTO_TEST_CASE(flatfile_flush)
{
    const auto data_dir = m_args.GetDataDirBase();
    FlatFileSeq seq(data_dir, "a", 100);

    bool out_of_space;
    seq.Allocate(FlatFilePos(0, 0), 1, out_of_space);

    // Flush without finalize should not truncate file.
    seq.Flush(FlatFilePos(0, 1));
    BOOST_CHECK_EQUAL(fs::file_size(seq.FileName(FlatFilePos(0, 1))), 100U);

    // Flush with finalize should truncate file.
    seq.Flush(FlatFilePos(0, 1), true);
    BOOST_CHECK_EQUAL(fs::file_size(seq.FileName(FlatFilePos(0, 1))), 1U);
}

BOOST_AUTO_TEST_CASE(flatfile_stays_open)
{
    const auto data_dir = m_args.GetDataDirBase();
    const FlatFileSeq seq(data_dir, "a", 100);
    OpenFlatFile file{seq};

    const std::vector<std::byte> data1(3, std::byte{1});
    const std::vector<std::byte> data2(5, std::byte{2});
    const FlatFilePos pos1(0, 0);
    const FlatFilePos pos2(0, 3);
    const FlatFilePos next_file(1, 0);

    // What the open file has at a position, and what another handle finds there
    const auto open_file_has = [&](const FlatFilePos& pos, const std::vector<std::byte>& expected) {
        std::vector<std::byte> data(expected.size());
        return file.Read(pos, data) && data == expected;
    };
    const auto other_handle_has = [&](const FlatFilePos& pos, const std::vector<std::byte>& expected) {
        std::vector<std::byte> data(expected.size());
        AutoFile other{seq.Open(pos, /*read_only=*/true)};
        other.read(data);
        return data == expected;
    };

    // Reading does not open a file.
    BOOST_CHECK(!open_file_has(pos1, data1));

    // Everything can be read as soon as it is written.
    BOOST_CHECK(file.Write(pos1, data1));
    BOOST_CHECK(file.Write(pos2, data2));
    BOOST_CHECK(open_file_has(pos1, data1));
    BOOST_CHECK(open_file_has(pos2, data2));
    BOOST_CHECK(other_handle_has(pos1, data1));
    BOOST_CHECK(other_handle_has(pos2, data2));

    // The file is still open. Windows does not remove an open file. Other systems only remove its name,
    // and then the next write does not make a new one.
#ifdef WIN32
    BOOST_CHECK_THROW(fs::remove(seq.FileName(pos1)), fs::filesystem_error);
#else
    BOOST_CHECK(fs::remove(seq.FileName(pos1)));
    BOOST_CHECK(file.Write(pos1, data1));
    BOOST_CHECK(!fs::exists(seq.FileName(pos1)));
#endif

    // The next file takes its place.
    BOOST_CHECK(file.Write(next_file, data2));
    BOOST_CHECK(!open_file_has(pos1, data1));
    BOOST_CHECK(open_file_has(next_file, data2));
    BOOST_CHECK(other_handle_has(next_file, data2));
#ifdef WIN32
    BOOST_CHECK(fs::remove(seq.FileName(pos1)));
#endif

    // Every system removes the file when it is closed, and the next write makes a new one.
    file.Close();
    BOOST_CHECK(!open_file_has(next_file, data2));
    BOOST_CHECK(fs::remove(seq.FileName(next_file)));
    BOOST_CHECK(file.Write(next_file, data1));
    BOOST_CHECK(open_file_has(next_file, data1));
    BOOST_CHECK(other_handle_has(next_file, data1));

    // Reading fails after the end of the file, and the next write works all the same.
    BOOST_CHECK(!open_file_has(FlatFilePos(1, 1000), data1));
    BOOST_CHECK(file.Write(FlatFilePos(1, 3), data2));
    BOOST_CHECK(open_file_has(next_file, data1));
    BOOST_CHECK(open_file_has(FlatFilePos(1, 3), data2));
}

BOOST_AUTO_TEST_CASE(flatfile_stays_open_random)
{
    const auto data_dir = m_args.GetDataDirBase();
    const FlatFileSeq seq(data_dir, "a", 16 * 1024);
    OpenFlatFile file{seq};
    std::vector<std::byte> expected;

    for (int i = 0; i < 300; ++i) {
        // Most of the time add to the end, like a new block. Sometimes write over something, like the undo
        // data with -reindex.
        const bool append{InsecureRandRange(4) != 0};
        const size_t begin = append ? expected.size() : InsecureRandRange(expected.size() + 1);
        const auto data{g_insecure_rand_ctx.randbytes<std::byte>(1 + InsecureRandRange(10000))};
        if (append) {
            bool out_of_space;
            seq.Allocate(FlatFilePos(0, begin), data.size(), out_of_space);
            BOOST_REQUIRE(!out_of_space);
        }
        BOOST_REQUIRE(file.Write(FlatFilePos(0, begin), data));
        expected.resize(std::max(expected.size(), begin + data.size()));
        std::copy(data.begin(), data.end(), expected.begin() + begin);

        // Read something from anywhere, from the open file and through another handle.
        const size_t from = InsecureRandRange(expected.size());
        const size_t size = 1 + InsecureRandRange(std::min<size_t>(expected.size() - from, 10000));
        const std::vector<std::byte> wanted(expected.begin() + from, expected.begin() + from + size);
        std::vector<std::byte> found(size);
        BOOST_REQUIRE(file.Read(FlatFilePos(0, from), found));
        BOOST_REQUIRE(found == wanted);
        found.assign(size, std::byte{0});
        AutoFile other{seq.Open(FlatFilePos(0, from), /*read_only=*/true)};
        other.read(found);
        BOOST_REQUIRE(found == wanted);
    }
}

BOOST_AUTO_TEST_SUITE_END()
