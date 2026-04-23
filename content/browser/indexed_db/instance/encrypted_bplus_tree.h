#ifndef CONTENT_BROWSER_INDEXED_DB_INSTANCE_ENCRYPTED_BPLUS_TREE_H_
#define CONTENT_BROWSER_INDEXED_DB_INSTANCE_ENCRYPTED_BPLUS_TREE_H_

#include <stdint.h>
#include <vector>
#include <optional>
#include <string>

#include "base/memory/raw_ptr.h"
#include "third_party/blink/public/common/indexeddb/indexeddb_key.h"

namespace content {
namespace indexed_db {
class TransactionalLevelDBTransaction;
}
}

namespace content::indexed_db {

using BPlusNodeId = int64_t;
using SurrogateID = int64_t;

constexpr int kBPlusTreeDegree = 10; 

class BPlusNode {
 public:
  BPlusNode();
  ~BPlusNode();

  BPlusNode(const BPlusNode&) = delete;
  BPlusNode& operator=(const BPlusNode&) = delete;
  BPlusNode(BPlusNode&&) noexcept;
  BPlusNode& operator=(BPlusNode&&) noexcept;

  BPlusNodeId id = -1;
  bool is_leaf = true;
  
  std::vector<blink::IndexedDBKey> keys;
  std::vector<BPlusNodeId> children;
  std::vector<SurrogateID> values;

  BPlusNodeId next_leaf = -1;
  BPlusNodeId prev_leaf = -1;

  std::string Encode() const;
  static std::optional<BPlusNode> Decode(std::string_view slice);
};

class EncryptedBPlusTree {
 public:
  EncryptedBPlusTree(TransactionalLevelDBTransaction* transaction, int64_t database_id, int64_t object_store_id);
  ~EncryptedBPlusTree();

  std::optional<BPlusNode> ReadNode(BPlusNodeId id);
  bool WriteNode(const BPlusNode& node);

  std::optional<SurrogateID> Search(const blink::IndexedDBKey& key);
  bool Insert(const blink::IndexedDBKey& key, SurrogateID value);

 private:
  std::string GenerateNodeLevelDBKey(BPlusNodeId id) const;
  BPlusNodeId AllocateNodeId();
  
  bool InsertNonFull(BPlusNodeId node_id, const blink::IndexedDBKey& key, SurrogateID value);
  bool SplitChild(BPlusNodeId parent_id, int index, BPlusNodeId child_id);

  raw_ptr<TransactionalLevelDBTransaction> transaction_;
  int64_t database_id_;
  int64_t object_store_id_;
  
  BPlusNodeId root_id_ = 0; 

  static const uint8_t kKey[32];
};

}  // namespace content::indexed_db

#endif  // CONTENT_BROWSER_INDEXED_DB_INSTANCE_ENCRYPTED_BPLUS_TREE_H_
