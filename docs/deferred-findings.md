# Deferred review findings

One line per finding, with its file first. The next change of that file fixes it.

- `src/lib/film.cc`: the video identifier does not encode the picture encryption, so a picture match needs a read of its header; encoding `encrypt_picture()` in the identifier would rename the caches of all encrypted films.
- `src/lib/film.cc`: the reuse policy (`asset_is_reusable`, about 60 lines) could move to its own file, `dcp_asset_reuse.cc`/`.h`.
- `src/lib/film.cc`: reusing an encrypted asset does not compare its key ID with the film key; a copy with another key cannot be decrypted, and no error is shown (already in the code before this pull request).
- `src/lib/film.cc`: reusing a video asset does not compare `three_d()`; a stereo film may get a mono asset.
- `src/lib/reel_writer.cc`: `find_asset` returns the first match, so a picture with the wrong encryption that comes first makes every run encode again (performance only).
- `src/lib/reel_writer.cc`: the picture-asset construction with a frame rate in `setup_video` repeats the choice between JPEG2000 and MPEG2 of `open_picture_asset`.
- `src/lib/film.cc`: `has_text_if` takes a `std::function`, and `burnt_in_use` and `unburnt_in_use` are each used once; a `bool` parameter would do.
- `src/lib/dcp_content.cc`: three `push_back` calls differ only in the asset type.
- `test/encryption_test.cc`: the DCP read and single-CPL check repeat `cpl_picture_encrypted`; the mixed-DCP fixture is inline.
- `test/encryption_test.cc`: `unreadable_remembered_picture_is_made_again_test` does not check the second picture file.
- `src/lib/j2k_encoder.cc`: the comment "as upstream does" refers to history.
