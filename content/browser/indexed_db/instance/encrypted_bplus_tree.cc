#include "content/browser/indexed_db/instance/encrypted_bplus_tree.h"

#include "content/browser/indexed_db/indexed_db_leveldb_coding.h"
#include "components/services/storage/indexed_db/transactional_leveldb/transactional_leveldb_transaction.h"
#include "crypto/aead.h"
#include "crypto/random.h"
#include "base/numerics/safe_conversions.h"

namespace content::indexed_db {

const uint8_t EncryptedBPlusTree::kKey[32] = {
    0x00, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07,
    0x08, 0x09, 0x0a, 0x0b, 0x0c, 0x0d, 0x0e, 0x0f,
    0x10, 0x11, 0x12, 0x13, 0x14, 0x15, 0x16, 0x17,
    0x18, 0x19, 0x1a, 0x1b, 0x1c, 0x1d, 0x1e, 0x1f};

BPlusNode::BPlusNode() = default;
BPlusNode::~BPlusNode() = default;
BPlusNode::BPlusNode(BPlusNode&&) noexcept = default;
BPlusNode& BPlusNode::operator=(BPlusNode&&) noexcept = default;

std::string BPlusNode::Encode() const {
  std::string buffer;
  EncodeByte(0x01, &buffer); // Version byte
  EncodeInt(id, &buffer);
  EncodeBool(is_leaf, &buffer);
  
  EncodeInt(base::checked_cast<int64_t>(keys.size()), &buffer);
  for (const auto& key : keys) {
    EncodeIDBKey(key, &buffer);
  }
  
  if (is_leaf) {
    EncodeInt(next_leaf, &buffer);
    EncodeInt(prev_leaf, &buffer);
    EncodeInt(base::checked_cast<int64_t>(values.size()), &buffer);
    for (SurrogateID val : values) {
      EncodeInt(val, &buffer);
    }
  } else {
    EncodeInt(base::checked_cast<int64_t>(children.size()), &buffer);
    for (BPlusNodeId child : children) {
      EncodeInt(child, &buffer);
    }
  }
  return buffer;
}

std::optional<BPlusNode> BPlusNode::Decode(std::string_view slice) {
  BPlusNode node;
  unsigned char version;
  if (!DecodeByte(&slice, &version) || version != 0x01) return std::nullopt;
  if (!DecodeInt(&slice, &node.id)) return std::nullopt;
  if (!DecodeBool(&slice, &node.is_leaf)) return std::nullopt;
  
  int64_t keys_size = 0;
  if (!DecodeInt(&slice, &keys_size)) return std::nullopt;
  for (int64_t i = 0; i < keys_size; ++i) {
    blink::IndexedDBKey key = DecodeIDBKey(&slice);
    if (!key.IsValid()) return std::nullopt;
    node.keys.push_back(std::move(key));
  }
  
  if (node.is_leaf) {
    if (!DecodeInt(&slice, &node.next_leaf)) return std::nullopt;
    if (!DecodeInt(&slice, &node.prev_leaf)) return std::nullopt;
    
    int64_t values_size = 0;
    if (!DecodeInt(&slice, &values_size)) return std::nullopt;
    for (int64_t i = 0; i < values_size; ++i) {
      SurrogateID val;
      if (!DecodeInt(&slice, &val)) return std::nullopt;
      node.values.push_back(val);
    }
  } else {
    int64_t children_size = 0;
    if (!DecodeInt(&slice, &children_size)) return std::nullopt;
    for (int64_t i = 0; i < children_size; ++i) {
      BPlusNodeId child;
      if (!DecodeInt(&slice, &child)) return std::nullopt;
      node.children.push_back(child);
    }
  }
  return node;
}

EncryptedBPlusTree::EncryptedBPlusTree(TransactionalLevelDBTransaction* transaction, int64_t database_id, int64_t object_store_id) 
  : transaction_(transaction), database_id_(database_id), object_store_id_(object_store_id) {}
  
EncryptedBPlusTree::~EncryptedBPlusTree() = default;

std::string EncryptedBPlusTree::GenerateNodeLevelDBKey(BPlusNodeId id) const {
  std::string db_key;
  KeyPrefix prefix(database_id_, object_store_id_, 5);
  db_key.append(prefix.Encode());
  EncodeInt(id, &db_key);
  return db_key;
}

bool EncryptedBPlusTree::WriteNode(const BPlusNode& node) {
  std::string cleartext = node.Encode();
  
  crypto::Aead aead(crypto::Aead::AES_256_GCM, kKey);
  std::vector<uint8_t> nonce(aead.NonceLength());
  crypto::RandBytes(nonce);
  
  std::vector<uint8_t> clear_bytes(cleartext.begin(), cleartext.end());
  std::vector<uint8_t> ciphertext = aead.Seal(clear_bytes, nonce, base::span<const uint8_t>());
  
  std::string payload;
  payload.push_back(0x01);
  payload.append(nonce.begin(), nonce.end());
  payload.append(ciphertext.begin(), ciphertext.end());
  
  transaction_->Put(GenerateNodeLevelDBKey(node.id), &payload);
  return true;
}

std::optional<BPlusNode> EncryptedBPlusTree::ReadNode(BPlusNodeId id) {
  std::string payload;
  bool found = false;
  leveldb::Status s = transaction_->Get(GenerateNodeLevelDBKey(id), &payload, &found);
  if (!s.ok() || !found) return std::nullopt;
  
  if (payload.size() <= 13 || payload[0] != 0x01) return std::nullopt;
  
  crypto::Aead aead(crypto::Aead::AES_256_GCM, kKey);
  base::span<const uint8_t> payload_span(reinterpret_cast<const uint8_t*>(payload.data()), payload.size());
  base::span<const uint8_t> nonce = payload_span.subspan(1u, aead.NonceLength());
  base::span<const uint8_t> ciphertext = payload_span.subspan(1u + aead.NonceLength());
  
  auto decrypted = aead.Open(ciphertext, nonce, base::span<const uint8_t>());
  if (!decrypted) return std::nullopt;
  
  std::string_view cleartext(reinterpret_cast<const char*>(decrypted->data()), decrypted->size());
  return BPlusNode::Decode(cleartext);
}

std::optional<SurrogateID> EncryptedBPlusTree::Search(const blink::IndexedDBKey& key) {
  std::optional<BPlusNode> current = ReadNode(root_id_);
  if (!current) return std::nullopt;

  while (!current->is_leaf) {
    int i = 0;
    while (i < static_cast<int>(current->keys.size()) && (current->keys[i].IsLessThan(key) || current->keys[i].Equals(key))) {
      i++;
    }
    current = ReadNode(current->children[i]);
    if (!current) return std::nullopt;
  }

  int i = 0;
  while (i < static_cast<int>(current->keys.size()) && current->keys[i].IsLessThan(key)) {
    i++;
  }
  
  if (i < static_cast<int>(current->keys.size()) && current->keys[i].Equals(key)) {
    return current->values[i];
  }

  return std::nullopt;
}

bool EncryptedBPlusTree::Insert(const blink::IndexedDBKey& key, SurrogateID value) {
  std::optional<BPlusNode> root = ReadNode(root_id_);
  if (!root) {
    // Tree is empty, create root
    BPlusNode new_root;
    new_root.id = root_id_;
    new_root.is_leaf = true;
    new_root.keys.push_back(key.Clone());
    new_root.values.push_back(value);
    WriteNode(new_root);
    return true;
  }

  if (root->keys.size() == 2 * kBPlusTreeDegree - 1) {
    // Root is full, must split
    BPlusNode new_root;
    new_root.id = AllocateNodeId();
    new_root.is_leaf = false;
    new_root.children.push_back(root_id_); // Old root becomes 0th child
    
    // Update root_id pointer
    BPlusNodeId old_root_id = root_id_;
    root_id_ = new_root.id; 
    WriteNode(new_root);

    SplitChild(new_root.id, 0, old_root_id);
    InsertNonFull(new_root.id, key, value);
    // TODO: Write metadata table indicating new root_id_!
  } else {
    InsertNonFull(root_id_, key, value);
  }
  return true;
}

bool EncryptedBPlusTree::InsertNonFull(BPlusNodeId node_id, const blink::IndexedDBKey& key, SurrogateID value) {
  std::optional<BPlusNode> node = ReadNode(node_id);
  if (!node) return false;

  int i = node->keys.size() - 1;

  if (node->is_leaf) {
    // Append dummy space
    node->keys.push_back(key.Clone());
    node->values.push_back(value);

    // Shift elements right
    while (i >= 0 && key.IsLessThan(node->keys[i])) {
      node->keys[i + 1] = std::move(node->keys[i]);
      node->values[i + 1] = node->values[i];
      i--;
    }
    node->keys[i + 1] = key.Clone();
    node->values[i + 1] = value;
    
    WriteNode(node.value());
  } else {
    while (i >= 0 && key.IsLessThan(node->keys[i])) {
      i--;
    }
    i++;
    
    std::optional<BPlusNode> child = ReadNode(node->children[i]);
    if (child && child->keys.size() == 2 * kBPlusTreeDegree - 1) {
      SplitChild(node->id, i, child->id);
      node = ReadNode(node->id); // reload after split updated parent
      if (node->keys[i].IsLessThan(key)) {
        i++;
      }
    }
    InsertNonFull(node->children[i], key, value);
  }
  return true;
}

bool EncryptedBPlusTree::SplitChild(BPlusNodeId parent_id, int index, BPlusNodeId child_id) {
  std::optional<BPlusNode> parent = ReadNode(parent_id);
  std::optional<BPlusNode> child = ReadNode(child_id);
  if (!parent || !child) return false;

  BPlusNode new_child;
  new_child.id = AllocateNodeId();
  new_child.is_leaf = child->is_leaf;
  
  int t = kBPlusTreeDegree;
  
  if (child->is_leaf) {
    // Leaf split: copy the second half of child to new_child
    for (int j = 0; j < t; j++) {
      new_child.keys.push_back(child->keys[j + t - 1].Clone());
      new_child.values.push_back(child->values[j + t - 1]);
    }
    child->keys.resize(t - 1);
    child->values.resize(t - 1);

    // Linked list updates
    new_child.next_leaf = child->next_leaf;
    new_child.prev_leaf = child->id;
    child->next_leaf = new_child.id;
    
    // Parent gets the smallest key of the new leaf as the routing key
    parent->keys.push_back(blink::IndexedDBKey(blink::mojom::IDBKeyType::Number));
    for (int j = parent->keys.size() - 1; j > index; j--) {
      parent->keys[j] = std::move(parent->keys[j - 1]);
    }
    parent->keys[index] = new_child.keys[0].Clone();
  } else {
    // Internal node split: move the second half of child to new_child
    for (int j = 0; j < t - 1; j++) {
      new_child.keys.push_back(child->keys[j + t].Clone());
    }
    for (int j = 0; j < t; j++) {
      new_child.children.push_back(child->children[j + t]);
    }
    // Middle key moves UP to parent
    parent->keys.push_back(blink::IndexedDBKey(blink::mojom::IDBKeyType::Number));
    for (int j = parent->keys.size() - 1; j > index; j--) {
      parent->keys[j] = std::move(parent->keys[j - 1]);
    }
    parent->keys[index] = child->keys[t - 1].Clone();
    
    child->keys.resize(t - 1);
    child->children.resize(t);
  }

  parent->children.insert(parent->children.begin() + index + 1, new_child.id);

  WriteNode(child.value());
  WriteNode(new_child);
  WriteNode(parent.value());
  
  // Update the neighbor's prev_leaf to point to new_child if applicable
  if (new_child.is_leaf && new_child.next_leaf != -1) {
    std::optional<BPlusNode> neighbor = ReadNode(new_child.next_leaf);
    if (neighbor) {
      neighbor->prev_leaf = new_child.id;
      WriteNode(neighbor.value());
    }
  }

  return true;
}

BPlusNodeId EncryptedBPlusTree::AllocateNodeId() {
  static BPlusNodeId seq = 1;
  return seq++; 
}

}  // namespace content::indexed_db
