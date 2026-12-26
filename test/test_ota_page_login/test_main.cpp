#include <gtest/gtest.h>
#include <algorithm>
#include <set>
#include <string>
#include <vector>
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

// Not MD5, but it shows what is hashed, in which pieces does not matter.
static std::vector<std::string> hashed;
struct FakeMd5 {
  std::string text;
  void update(const char* data, size_t len) { text.append(data, len); }
  void hex(char (&out)[33]) {
    hashed.push_back(text);
    uint64_t h = 14695981039346656037ull;
    for (char c : text) h = (h ^ (uint8_t)c) * 1099511628211ull;
    snprintf(out, sizeof(out), "%016llx%016llx", (unsigned long long)h, (unsigned long long)~h);
  }
};
static std::string md5(const std::string& text) {
  FakeMd5 m;
  m.update(text.data(), text.size());
  char out[33];
  m.hex(out);
  return out;
}
static std::string answer(const std::string& password, const std::string& method = "GET", const std::string& user = "ota") {
  return md5(md5(user + ":Login Required:" + password) + ":n1:00000001:c1:auth:" + md5(method + ":/update"));
}
static std::string header(const std::string& response, const std::string& user = "ota") {
  return "username=\"" + user + "\", realm=\"Login Required\", nonce=\"n1\", uri=\"/update\", response=\"" + response +
         "\", opaque=\"o\", qop=auth, nc=00000001, cnonce=\"c1\"";
}
static bool ok(const std::string& h, const char* method = "GET", const char* password = "abcd2345") {
  return OtaPageLogin::digestOk<FakeMd5>(h.c_str(), method, password);
}

TEST(OtaPageLogin, TheRightDigestPasses) {
  EXPECT_TRUE(ok(header(answer("abcd2345"))));
  hashed.clear();
  ok(header(answer("abcd2345")));
  EXPECT_NE(hashed.end(), std::find(hashed.begin(), hashed.end(), "ota:Login Required:abcd2345"));
}

TEST(OtaPageLogin, AWrongDigestDoesNot) {
  EXPECT_FALSE(ok(header(answer("abcd2346"))));
  EXPECT_FALSE(ok(header(answer("abcd2345")), "POST"));              // made for another method
  EXPECT_FALSE(ok(header(answer("abcd2345", "GET", "x"), "x")));     // another user
  EXPECT_FALSE(ok(header("")));
  EXPECT_FALSE(ok(header(answer("abcd2345").substr(0, 31))));
  EXPECT_FALSE(ok(header(answer("abcd2345") + "0")));
}

TEST(OtaPageLogin, MissingFieldsDoNotPass) {
  EXPECT_FALSE(ok(""));
  EXPECT_FALSE(ok(","));
  EXPECT_FALSE(ok("response"));
  EXPECT_FALSE(ok("response="));
  EXPECT_FALSE(ok("response=\""));
  EXPECT_FALSE(ok("username=ota"));
  EXPECT_FALSE(ok("username=ota,response=" + md5("")));
  EXPECT_FALSE(ok("nonce=n1,response=" + answer("abcd2345")));
}

// A String that found no memory gives a null pointer.
TEST(OtaPageLogin, NoTextIsNoLogin) {
  EXPECT_FALSE(OtaPageLogin::digestOk<FakeMd5>(nullptr, "GET", "abcd2345"));
  EXPECT_FALSE(OtaPageLogin::isPagePath(nullptr));
}

TEST(OtaPageLogin, NobodyLogsInWithoutAPassword) {
  EXPECT_FALSE(ok(header(answer("")), "GET", ""));
}

// The library wraps the length of what it hashes at 65536, and drops parts when memory is low.
TEST(OtaPageLogin, ALongHeaderNeverPasses) {
  EXPECT_FALSE(ok("nonce=" + std::string(65467, 'a') + ",response=d41d8cd98f00b204e9800998ecf8427e"));
  std::string h = header(answer("abcd2345"));
  h += ",x=" + std::string(OtaPageLogin::MaxHeader - h.size() - 3, 'a');
  EXPECT_TRUE(ok(h));
  EXPECT_FALSE(ok(h + "a"));
}

TEST(OtaPageLogin, OnlyItsOwnPathsAskForTheLogin) {
  for (const char* path : {"/", "/log", "/log/x", "/update", "/update/", "/update/identity"}) {
    EXPECT_TRUE(OtaPageLogin::isPagePath(path)) << path;
  }
  for (const char* path : {"", "/api/session", "/x", "/logs", "/updates", "/favicon.ico"}) {
    EXPECT_FALSE(OtaPageLogin::isPagePath(path)) << path;
  }
}

int main(int argc, char** argv) {
  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}
