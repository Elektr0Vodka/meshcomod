#include <gtest/gtest.h>
#include <cstring>

// ClientACL only needs a filesystem to load and save, which these tests do not do.
struct File {
  operator bool() const { return false; }
  size_t read(uint8_t*, size_t) { return 0; }
  size_t write(const uint8_t*, size_t) { return 0; }
  void close() {}
};
struct StubFS {
  bool exists(const char*) { return false; }
  bool remove(const char*) { return false; }
  bool mkdir(const char*) { return false; }
  File open(const char*, const char* = "r", bool = false) { return File(); }
};
#define FILESYSTEM StubFS

#include "helpers/ClientACL.cpp"

namespace mesh {
Identity::Identity() { memset(pub_key, 0, sizeof(pub_key)); }
LocalIdentity::LocalIdentity() : Identity() { memset(prv_key, 0, sizeof(prv_key)); }
void LocalIdentity::calcSharedSecret(uint8_t* secret, const uint8_t*) const { memset(secret, 0, PUB_KEY_SIZE); }
}  // namespace mesh

namespace {

struct AclFixture {
  mesh::LocalIdentity self;
  ClientACL acl;
  uint8_t key_a[PUB_KEY_SIZE];
  uint8_t key_b[PUB_KEY_SIZE];

  AclFixture() {
    memset(key_a, 0xA1, sizeof(key_a));
    memset(key_b, 0xB2, sizeof(key_b));
    EXPECT_TRUE(acl.applyPermissions(self, key_a, PUB_KEY_SIZE, PERM_ACL_ADMIN));
    EXPECT_TRUE(acl.applyPermissions(self, key_b, PUB_KEY_SIZE, PERM_ACL_READ_ONLY));
    EXPECT_EQ(2, acl.getNumClients());
  }
};

}  // namespace

TEST(ClientACL, EmptyKeyPrefixDeletesNothing) {
  AclFixture fx;
  EXPECT_FALSE(fx.acl.applyPermissions(fx.self, fx.key_a, 0, PERM_ACL_GUEST));
  EXPECT_EQ(2, fx.acl.getNumClients());
  EXPECT_NE(nullptr, fx.acl.getClient(fx.key_a, PUB_KEY_SIZE));
  EXPECT_NE(nullptr, fx.acl.getClient(fx.key_b, PUB_KEY_SIZE));
}

TEST(ClientACL, PartialKeyDeletesOnlyTheMatchingEntry) {
  AclFixture fx;
  EXPECT_TRUE(fx.acl.applyPermissions(fx.self, fx.key_b, 1, PERM_ACL_GUEST));
  EXPECT_EQ(1, fx.acl.getNumClients());
  EXPECT_NE(nullptr, fx.acl.getClient(fx.key_a, PUB_KEY_SIZE));
  EXPECT_EQ(nullptr, fx.acl.getClient(fx.key_b, PUB_KEY_SIZE));
}

int main(int argc, char** argv) {
  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}
