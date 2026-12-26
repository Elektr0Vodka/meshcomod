#include <gtest/gtest.h>
#include <set>
#include <string>
#include "../../src/helpers/esp32/OtaPageLogin.h"

static uint32_t next_random;
static uint32_t counting() { return next_random++; }

TEST(OtaPageLogin, PasswordIsEasyToType) {
  char password[OtaPageLogin::PasswordSize];
  std::set<char> used;
  for (next_random = 0; next_random < 32;) {
    OtaPageLogin::generate(password, counting);
    ASSERT_EQ(8u, strlen(password));
    used.insert(password, password + 8);
  }
  EXPECT_EQ(32u, used.size());   // every value of 5 random bits has its own character
  for (char c : used) {
    EXPECT_TRUE((c >= 'a' && c <= 'z') || (c >= '2' && c <= '9')) << c;
    EXPECT_EQ(nullptr, strchr("lo01", c)) << c;
  }
}

TEST(OtaPageLogin, EveryCharacterTakesItsOwnRandomNumber) {
  char password[OtaPageLogin::PasswordSize];
  next_random = 100;
  OtaPageLogin::generate(password, counting);
  EXPECT_EQ(108u, next_random);
}

TEST(OtaPageLogin, ReplyKeepsItsFirstLine) {
  char reply[OtaPageLogin::ReplySize] = "Started: http://192.168.4.1/update";
  OtaPageLogin::append(reply, sizeof(reply), "", "abcd2345");
  EXPECT_STREQ("Started: http://192.168.4.1/update\nUser: ota\nPassword: abcd2345", reply);
}

TEST(OtaPageLogin, ReplyNamesTheWifiAddressToo) {
  char reply[OtaPageLogin::ReplySize] = "Started: http://192.168.4.1/update";
  OtaPageLogin::append(reply, sizeof(reply), "192.168.1.20", "abcd2345");
  EXPECT_STREQ("Started: http://192.168.4.1/update\nOn Wi-Fi: http://192.168.1.20/update\n"
               "User: ota\nPassword: abcd2345", reply);
}

// One frame to an app holds 160 bytes (MAX_FRAME_SIZE 176, 16 of them for the header).
TEST(OtaPageLogin, TheLongestReplyFitsOneFrame) {
  char reply[OtaPageLogin::ReplySize] = "Started: http://255.255.255.255/update";
  OtaPageLogin::append(reply, sizeof(reply), "255.255.255.255", "abcd2345");
  const std::string text = reply;
  EXPECT_LT(text.size(), 159u);
  EXPECT_EQ("\nPassword: abcd2345", text.substr(text.size() - 19));
}

TEST(OtaPageLogin, NeverWritesPastTheBuffer) {
  char reply[40] = "Started: http://192.168.4.1/update";
  reply[39] = 0;
  char* const small = reply;
  OtaPageLogin::append(small, 38, "192.168.1.20", "abcd2345");
  EXPECT_EQ(37u, strlen(small));
  EXPECT_EQ(0, reply[38]);
}

int main(int argc, char** argv) {
  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}
