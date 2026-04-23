# ![Logo](chrome/app/theme/chromium/product_logo_64.png) Chromium

Chromium is an open-source browser project that aims to build a safer, faster,
and more stable way for all users to experience the web.

The project's web site is https://www.chromium.org.

To check out the source code locally, don't use `git clone`! Instead,
follow [the instructions on how to get the code](docs/get_the_code.md).

Documentation in the source is rooted in [docs/README.md](docs/README.md).

Learn how to [Get Around the Chromium Source Code Directory
Structure](https://www.chromium.org/developers/how-tos/getting-around-the-chrome-source-code).

For historical reasons, there are some small top level directories. Now the
guidance is that new top level directories are for product (e.g. Chrome,
Android WebView, Ash). Even if these products have multiple executables, the
code should be in subdirectories of the product.

If you found a bug, please file it at https://crbug.com/new.

---

# GDPR IndexedDB Anonymization & Encryption (Fork)

This fork of Chromium implements a advanced security layer for IndexedDB to ensure GDPR compliance at the storage level.

## Key Features

- **Key Anonymization (Mapping System)**: Standard IndexedDB keys (Strings, Arrays) are automatically intercepted and replaced by numeric **Surrogate IDs** before being stored in LevelDB. This prevents PII (Personally Identifiable Information) from appearing in filenames or database keys at rest.
- **Encrypted B+ Tree Indexing**: To maintain full support for ordered Range Queries while using anonymized keys, a custom **B+ Tree engine** has been implemented. All B+ Tree nodes are encrypted with **AES-256-GCM** and stored in an isolated LevelDB namespace.
- **Asynchronous Value Encryption**: Value payloads are encrypted/decrypted asynchronously using `base::ThreadPool`. This offloads heavy cryptographic operations from the IndexedDB sequence, preventing UI jank.
- **Enhanced Telemetry**: New UMA histograms added to track encryption overhead and performance impact.

### Architecture Overview

1. **Interception (Hook)**: `BackingStore::Transaction` intercepts all `Put` and `Get` operations.
2. **Surrogate ID Lookup**: The system checks the encrypted B+ Tree to find or generate the numeric ID for a given user key.
3. **Storage**: LevelDB only sees the numeric ID. The real mapping is stored in the encrypted B+ Tree.
4. **Cursors**: `BPlusTreeCursor` provides seamless ordered traversal by navigating the B+ Tree and mapping back to LevelDB records.
