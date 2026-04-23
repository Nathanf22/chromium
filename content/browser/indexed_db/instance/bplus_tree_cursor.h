#ifndef CONTENT_BROWSER_INDEXED_DB_INSTANCE_BPLUS_TREE_CURSOR_H_
#define CONTENT_BROWSER_INDEXED_DB_INSTANCE_BPLUS_TREE_CURSOR_H_

#include "content/browser/indexed_db/instance/backing_store.h"
#include "content/browser/indexed_db/instance/encrypted_bplus_tree.h"
#include "third_party/blink/public/mojom/indexeddb/indexeddb.mojom.h"

namespace content::indexed_db {

// A cursor that iterates over the EncryptedBPlusTree to maintain accurate
// key ordering, decoupling it from LevelDB's native byte-ordering which
// is disrupted by the SurrogateID mapping.
class BPlusTreeCursor : public BackingStore::Cursor {
 public:
  // Constructs a cursor pointing to the beginning (or end) of the B+ Tree
  // based on the provided direction and key range.
  BPlusTreeCursor(std::unique_ptr<EncryptedBPlusTree> tree,
                  blink::mojom::IDBCursorDirection direction,
                  const blink::IndexedDBKeyRange& range);

  ~BPlusTreeCursor() override;

  const blink::IndexedDBKey& GetKey() const override;
  const blink::IndexedDBKey& GetPrimaryKey() const override;
  blink::IndexedDBKey TakeKey() && override;
  IndexedDBValue& GetValue() override;

  StatusOr<bool> Continue() override;
  StatusOr<bool> Continue(const blink::IndexedDBKey& key,
                          const blink::IndexedDBKey& primary_key) override;
  StatusOr<bool> Advance(uint32_t count) override;

  void SavePosition() override;
  Status TryResetToLastSavedPosition() override;

 private:
  // Loads the payload from LevelDB using the current leaf node's SurrogateID.
  Status LoadCurrentValue();

  std::unique_ptr<EncryptedBPlusTree> tree_;
  blink::mojom::IDBCursorDirection direction_;
  blink::IndexedDBKeyRange range_;

  // Iterator state
  BPlusNodeId current_leaf_id_ = -1;
  int current_index_ = 0; // Index inside the keys[] array of the current leaf.

  blink::IndexedDBKey current_key_;
  blink::IndexedDBKey current_primary_key_;
  IndexedDBValue current_value_;

  // Saved position state
  BPlusNodeId saved_leaf_id_ = -1;
  int saved_index_ = 0;
};

}  // namespace content::indexed_db

#endif  // CONTENT_BROWSER_INDEXED_DB_INSTANCE_BPLUS_TREE_CURSOR_H_
