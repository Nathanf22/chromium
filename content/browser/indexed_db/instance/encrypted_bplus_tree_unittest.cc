#include "content/browser/indexed_db/instance/encrypted_bplus_tree.h"

#include <memory>
#include <string>

#include "base/files/scoped_temp_dir.h"
#include "components/services/storage/indexed_db/transactional_leveldb/transactional_leveldb_transaction.h"
#include "content/browser/indexed_db/instance/backing_store_test_base.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "third_party/blink/public/common/indexeddb/indexeddb_key.h"

namespace content::indexed_db {
namespace {

class EncryptedBPlusTreeTest : public testing::Test {
 public:
  EncryptedBPlusTreeTest() {
    EXPECT_TRUE(temp_dir_.CreateUniqueTempDir());
  }
  
  ~EncryptedBPlusTreeTest() override = default;

  void SetUp() override {
    // Just for the standalone component testing without full LevelDB instantiation
    // we can test BPlusNode encoding and decoding seamlessly since it is stateless.
  }

 protected:
  base::ScopedTempDir temp_dir_;
};

TEST_F(EncryptedBPlusTreeTest, NodeEncodeDecode) {
  BPlusNode original;
  original.id = 42;
  original.is_leaf = true;
  original.next_leaf = 10;
  original.prev_leaf = 20;

  blink::IndexedDBKey key1(std::u16string(u"alice"));
  blink::IndexedDBKey key2(std::u16string(u"bob"));
  original.keys.push_back(key1);
  original.keys.push_back(key2);

  original.values.push_back(9001);
  original.values.push_back(9002);

  std::string encoded = original.Encode();
  std::optional<BPlusNode> decoded = BPlusNode::Decode(encoded);

  ASSERT_TRUE(decoded.has_value());
  EXPECT_EQ(decoded->id, 42);
  EXPECT_EQ(decoded->is_leaf, true);
  EXPECT_EQ(decoded->next_leaf, 10);
  EXPECT_EQ(decoded->prev_leaf, 20);

  ASSERT_EQ(decoded->keys.size(), 2u);
  EXPECT_EQ(decoded->keys[0].string(), u"alice");
  EXPECT_EQ(decoded->keys[1].string(), u"bob");

  ASSERT_EQ(decoded->values.size(), 2u);
  EXPECT_EQ(decoded->values[0], 9001);
  EXPECT_EQ(decoded->values[1], 9002);
}

}  // namespace
}  // namespace content::indexed_db
