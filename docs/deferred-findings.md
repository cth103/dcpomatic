# Deferred review findings

One line per finding, with its file first. The next change of that file fixes it.

- `src/lib/film.cc`: the video identifier does not encode the picture encryption, so a picture match needs a read of its header; encoding `encrypt_picture()` in the identifier would rename the caches of all encrypted films.
- `src/lib/film.cc`: the reuse policy (`asset_is_reusable`, about 60 lines) could move to its own file, `dcp_asset_reuse.cc`/`.h`.
- `src/lib/film.cc`: reusing an encrypted asset does not compare its key ID with the film key; a copy with another key cannot be decrypted, and no error is shown (already in the code before this pull request).
- `src/lib/film.cc`: reusing a video asset does not compare `three_d()`; a stereo film may get a mono asset.
- `src/lib/reel_writer.cc`: `find_asset` returns the first match, so a picture with the wrong encryption that comes first makes every run encode again (performance only).
- `src/lib/reel_writer.cc`: the JPEG2000/3D/MPEG2 choice is repeated in `new_picture_asset` and `open_picture_asset`; one helper that returns the kind would serve both.
- `src/lib/reel_writer.cc`: `reuse_existing_asset` takes a `type` that is constant at each call site; splitting it into a copy function and picture and sound functions would drop the switch.
- `src/lib/reel_writer.cc`: the pair of `dynamic_pointer_cast` into `_j2k_picture_asset` and `_mpeg2_picture_asset` is repeated; a `set_picture_asset` helper would serve both.
- `src/lib/reel_writer.cc`: the picture header is opened twice, in `find_remembered_picture` and in `reuse_existing_asset`; returning the opened picture would avoid it.
- `src/lib/reel_writer.cc`: the null-writer guard is repeated in five write functions; one predicate, or skipping picture frames for reused reels, would serve them.
- `src/lib/reel_writer.cc`: the picture encryption rule is written twice, in `find_remembered_picture` (from the header of the file) and in `asset_is_reusable` (from the DCP asset); one predicate needs a common data source.
- `src/lib/remembered_asset.h`: `RememberedAsset` does not store the encryption of the picture, so `find_remembered_picture` must read the header; storing it changes the format (old records would be made again).
- `src/lib/film.cc`: `has_text_if` takes a `std::function`, and `burnt_in_use` and `unburnt_in_use` are each used once; a `bool` parameter would do.
- `src/lib/dcp_content.cc`: three `push_back` calls differ only in the asset type.
- `test/encryption_test.cc`: the DCP read and single-CPL check repeat `cpl_picture_encrypted`; the mixed-DCP fixture is inline.
- `test/encryption_test.cc`: `unreadable_remembered_picture_is_made_again_test` does not check the second picture file.
- `src/lib/j2k_encoder.cc`: the comment "as upstream does" refers to history.
