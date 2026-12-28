#include "kestrel/version.hpp"

#include <gtest/gtest.h>

#include <string_view>

TEST(SmokeTest, ReportsConfiguredVersion) {
    const std::string_view ver = kestrel::version();
    ASSERT_FALSE(ver.empty());
    EXPECT_NE(ver.find('.'), std::string_view::npos);
}
