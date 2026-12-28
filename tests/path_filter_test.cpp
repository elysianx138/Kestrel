#include "kestrel/path_filter.hpp"

#include <gtest/gtest.h>

#include <filesystem>
#include <fstream>
#include <string>

namespace {

std::string path_to_utf8(const std::filesystem::path& p) {
    const std::u8string u8 = p.u8string();
    return std::string(reinterpret_cast<const char*>(u8.data()), u8.size());
}

}  // namespace

TEST(PathFilterTest, NormalizesSeparatorsCaseDotSegmentsAndExtendedPrefix) {
    EXPECT_EQ(kestrel::normalize_windows_path("C:/Users//Foo/Bar/"),
              R"(c:\users\foo\bar)");
    EXPECT_EQ(kestrel::normalize_windows_path(R"(C:\)"), R"(c:\)");
    EXPECT_EQ(kestrel::normalize_windows_path(R"(\\Server\Share\Folder\)"),
              R"(\\server\share\folder)");
    EXPECT_EQ(kestrel::normalize_windows_path(R"(C:\Windows\..\Users\Alice\notes.txt)"),
              R"(c:\users\alice\notes.txt)");
    EXPECT_EQ(kestrel::normalize_windows_path(R"(C:\Users\Alice\Desktop\..\..\..\Windows\System32\cmd.exe)"),
              R"(c:\windows\system32\cmd.exe)");
    EXPECT_EQ(kestrel::normalize_windows_path(R"(C:\.\Windows\System32\cmd.exe)"),
              R"(c:\windows\system32\cmd.exe)");
    EXPECT_EQ(kestrel::normalize_windows_path(R"(C:\..\Windows\x.txt)"),
              R"(c:\windows\x.txt)");
    EXPECT_EQ(kestrel::normalize_windows_path(R"(\\?\C:\Windows\System32\cmd.exe)"),
              R"(c:\windows\system32\cmd.exe)");
    EXPECT_EQ(kestrel::normalize_windows_path(R"(\\?\UNC\Server\Share\Folder\)"),
              R"(\\server\share\folder)");
}

TEST(PathFilterTest, ExcludesSystemPrefixCanonicallyNotByBasename) {
    kestrel::PathFilterConfig cfg;
    cfg.excluded_prefixes = {
        R"(C:\Windows)",
        R"(C:\Program Files)",
        R"(C:\Users\Alice\AppData\Local)",
        R"(C:\Users\Alice\AppData\Roaming)",
    };
    cfg.ignored_dir_names = {".git", "node_modules", "build"};

    kestrel::PathFilter filter(std::move(cfg));

    // True system prefix matches (including mixed slashes, case, dot-segments, extended prefix).
    EXPECT_TRUE(filter.should_exclude(R"(C:\Windows\System32\cmd.exe)"));
    EXPECT_TRUE(filter.should_exclude("c:/program files/app/bin.exe"));
    EXPECT_TRUE(filter.should_exclude(R"(C:\Users\Alice\AppData\Local\Temp\x.tmp)"));
    EXPECT_TRUE(filter.should_exclude(R"(C:\Users\Alice\AppData\Roaming\Code\x.json)"));
    EXPECT_TRUE(filter.should_exclude(R"(C:\Users\Alice\Desktop\..\..\..\Windows\System32\cmd.exe)"));
    EXPECT_TRUE(filter.should_exclude(R"(C:\.\Windows\System32\cmd.exe)"));
    EXPECT_TRUE(filter.should_exclude(R"(\\?\C:\Windows\System32\cmd.exe)"));

    // Must NOT match escaped path or prefix boundary collision.
    EXPECT_FALSE(filter.should_exclude(R"(C:\Windows\..\Users\Alice\notes.txt)"));
    EXPECT_FALSE(filter.should_exclude(R"(C:\WindowsOld\notes.txt)"));

    // CRITICAL contract from PRODUCT.md: user folder named AppData inside Desktop MUST NOT be excluded.
    EXPECT_FALSE(filter.should_exclude(R"(C:\Users\Alice\Desktop\AppData\report.pdf)"));
    EXPECT_FALSE(filter.should_exclude(R"(C:\Users\Alice\Desktop\AppData)", /*is_directory=*/true));
}

TEST(PathFilterTest, ExcludesIgnoredDirectoryComponentsWithoutExcludingSameNamedFiles) {
    kestrel::PathFilterConfig cfg;
    cfg.ignored_dir_names = {".git", "node_modules", "build", "out", "dist", "__pycache__"};
    kestrel::PathFilter filter(std::move(cfg));

    EXPECT_TRUE(filter.should_exclude(R"(D:\Projects\Kestrel\.git\config)"));
    EXPECT_TRUE(filter.should_exclude(R"(D:\Projects\Web\node_modules\lodash\index.js)"));
    EXPECT_TRUE(filter.should_exclude(R"(D:\Projects\Kestrel\BUILD\kestrel.exe)"));
    EXPECT_TRUE(filter.should_exclude(R"(D:\Projects\Kestrel\build)", /*is_directory=*/true));
    EXPECT_TRUE(filter.should_exclude(R"(D:\Projects\Kestrel\build\)"));

    // Extensionless files matching an ignored directory name must NOT be excluded as files.
    EXPECT_FALSE(filter.should_exclude(R"(D:\Projects\Kestrel\src\build)"));
    EXPECT_FALSE(filter.should_exclude(R"(D:\Notes\out)"));
    EXPECT_FALSE(filter.should_exclude(R"(D:\Projects\app\dist)"));
    EXPECT_FALSE(filter.should_exclude(R"(D:\Projects\Kestrel\src\build_info.cpp)"));
    EXPECT_FALSE(filter.should_exclude(R"(D:\Projects\Kestrel\docs\notes.md)"));
}

TEST(PathFilterTest, LoadsConfigurableIgnoreFileWithUtf8AndBom) {
    const auto temp_dir = std::filesystem::temp_directory_path() /
                          std::filesystem::path(u8"kestrel_路径测试_filter");
    std::filesystem::create_directories(temp_dir);
    const auto ignore_path = temp_dir / ".kestrelignore";
    {
        std::ofstream out(ignore_path, std::ios::binary);
        // UTF-8 BOM followed by comment, blank line, dir names, and absolute prefix.
        out << "\xEF\xBB\xBF# custom ignore rules\n";
        out << "\n";
        out << "  .cache  \n";
        out << "vendor\n";
        out << "D:\\TempCache\\\n";
    }

    kestrel::PathFilterConfig cfg;
    kestrel::PathFilter filter(std::move(cfg));
    EXPECT_TRUE(filter.load_ignore_file(path_to_utf8(ignore_path)));
    EXPECT_FALSE(filter.load_ignore_file(path_to_utf8(temp_dir / "missing.ignore")));

    EXPECT_TRUE(filter.should_exclude(R"(E:\Code\.cache\data.bin)"));
    EXPECT_TRUE(filter.should_exclude(R"(E:\Code\vendor\lib\a.h)"));
    EXPECT_TRUE(filter.should_exclude(R"(D:\TempCache\foo.tmp)"));
    EXPECT_FALSE(filter.should_exclude(R"(E:\Code\src\main.cpp)"));

    std::filesystem::remove_all(temp_dir);
}

TEST(PathFilterTest, DefaultsContainNoiseDirsAndHandleEmptyPaths) {
    const auto cfg = kestrel::PathFilterConfig::defaults();
    EXPECT_FALSE(cfg.ignored_dir_names.empty());

    kestrel::PathFilter filter(cfg);
    EXPECT_FALSE(filter.should_exclude(""));
    EXPECT_TRUE(filter.should_exclude(R"(D:\repo\.git\HEAD)"));
    EXPECT_TRUE(filter.should_exclude(R"(D:\repo\node_modules\a\b.js)"));
}
