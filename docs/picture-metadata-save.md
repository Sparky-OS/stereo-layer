# Saving a correction without recompressing JPEG or PNG

Call `Stereo::Picture::saveCorrection(path, options)` only after the person accepts **Save to file**.
It never runs during loading. The caller owns its per-file settings: on success clear the saved packing, eye order and swap;
on failure keep them; show `SaveResult::error` whenever it is not empty. The old shared swap xattr is consumed on success.

`Options::inputLayout` / `inputOrder` select an absolute interpretation, overriding an incorrect declaration.
`None` means use the current declaration or normal picture policy. `swapEyes` reverses that interpretation;
it is a correction, so applying it repeatedly would swap back. After success use default options to reload.
`View::Mono` writes a mono JPS declaration. LeftOnly/RightOnly retain the complete pair.
An explicit red/cyan choice uses `anaglyph` and `inputOrder`; the other anaglyph colour pairs have no JPS descriptor.

```cpp
Stereo::Picture::Options correction;
correction.swapEyes = true;
const auto saved = Stereo::Picture::saveCorrection(path, correction); // person's save action
if (saved.success) {
    clearPerFileCorrection(); // application's existing settings store
    reloadPicture();
}
if (!saved.error.isEmpty()) {
    showError(saved.error); // not saved and why, or saved with a kept choice that could not be removed
}
```

The candidate is compared with the eyes `Picture::load()` shows for the file, with the same choice, before the file is replaced. An unmarked picture is shown after its file's own orientation and a marked one as it is stored, so a picture stored turned (`Picture::appliedOrientation()`) is refused with that reason, untouched, and the choice stays.

The codec is in `libstereo-policy`, `stereo-jpeg.h`, shared with KImageFormats. Applications never construct descriptor bytes.
The format plugin still owns encoded image saves; this API owns metadata-only file transactions.

## Format sources

* VRex, *General Purpose Stereoscopic Data Descriptor* (1997), pp.3–6,
  [archived original](https://web.archive.org/web/20111030182549id_/http://www.vrex.com/developer/sterdesc.pdf),
  [identical mirror](https://paulbourke.org/stereoscopy/stereoimage/spec.pdf).
  APP3 contains `_JPSJPS_`, BE16 descriptor length, BE32 descriptor, optional descriptor extension,
  BE16 comment length, ASCII comment. Type 0 is mono (display byte 0/1/2); type 1 has layout
  1 rows, 2 side by side, 3 over/under, 4 red/cyan. Flags 0/1/2 are half height, half width,
  left-first/red-left. The high byte is separation for side by side or over/under, otherwise zero.
  Existing half-size flags, compatible separation, mono display, extension bytes and comment are retained.
  Reserved or unknown fields are refused. The historical sView trailing NUL is accepted and exact lengths are emitted on changes.
* CIPA, *Multi-Picture Format*, DC-007-Translation-2009,
  [published specification mirrored](https://seos.fr/blog/doc/DC-007_E.pdf), §§5.2.3, 5.2.4.2, 5.2.4.5 and 6.2.2.2.
  MPF TIFF offsets are relative to the TIFF header, both byte orders. A pair has two JPEG disparity entries
  (MP type `020002.H`), B101 LONG count 1 numbers its viewpoints from left to right.
  B204 LONG count 1 identifies the base viewpoint for calibration. Renumber both B101 ordinals and both B204 references
  together, preserving the physical base camera and its calibration values. MPEntry offsets, sizes, dependency references,
  and every other attribute remain byte-identical. An existing complete pair with valid B101/B204 fields is required;
  creating missing MPF structures would require relocating all indexed metadata and is refused.
* Extensions to the PNG 1.2 Specification, version 1.4.0, section 3.6, "sTER Indicator of Stereo Image"
  ([the register](http://www.libpng.org/pub/png/spec/register/pngext-1.4.0-pdg.html); in it since 1.3.0), and the
  W3C PNG Specification, third edition (2025), 5.2 to 5.6 for the signature, the chunk layout, the CRC and the order.
  The chunk holds one byte: "0: cross-fuse layout" ("the right-eye image appears at the left") and "1: diverging-fuse
  layout" ("the left-eye image appears at the left"); "If present, the sTER chunk must appear before the first IDAT
  chunk", and only one is allowed ("Multiple OK? No", section 2). It is written right after IHDR; an older sTER chunk
  anywhere is dropped; every other chunk and any bytes after IEND are kept as they are.
  The subimages "are arranged side-by-side", and a decoder splits an image W wide by "padding := 15 - ((W - 1) mod 16);
  if (padding > 7) then error; subimage_width := (W - padding) / 2", the right subimage starting "on a column that is
  evenly divisible by eight". So a PNG takes a correction only when the eyes it shows are what that split gives: a marked
  pair keeps its padding, and a pair cut in halves (chosen by hand, or a pair by its shape) needs a width divisible by 16.
  Any other width is refused with the width named; nothing is padded, cut or converted (Daniel, 2026-11-01: "either it
  works or not and the user must know"). Top and bottom, rows, columns, checkerboard, depth layouts and anaglyphs have
  no sTER value and are refused. `View::Mono` removes the chunk; PNG has no mark that says "not 3D", so a picture that
  would still be a pair by its shape without the chunk is refused with that reason. A PNG with a digital signature
  (dSIG, "In pairs, immediately after IHDR and before IEND", section 2) is refused, since any change would break it.
  The same rule is sView's (`StPngStereo::setupSter`, the edition's picture viewer).
* ITU-T T.81 (1992), [Annex B](https://www.w3.org/Graphics/JPEG/itu-t81.pdf): JPEG markers,
  segment lengths, SOS scans, FF00 byte stuffing and restart markers. All scans through EOI are parsed;
  fake signatures inside metadata or entropy are never treated as descriptors.

## Transaction and limits

The complete original is validated and decoded. JPS changes only its APP3 descriptor, adding it after the initial APP0/APP1
segments if absent. MPO changes only the four LONG fields above. Encoded JPEG scans are never passed to an encoder.
A temporary file in the same directory is written, flushed, read byte-for-byte and reopened through the format reader;
the chosen layout and both decoded eyes must match before replacement. Ownership, permissions, ACLs and other xattrs
are preserved; failure aborts. A concurrent modification detected before replacement also aborts. Replacement uses atomic
rename. This is not a lock against another program writing in the last interval before rename; callers should serialize saves.

Ambiguous descriptors, truncated segments/scans, invalid/cyclic TIFF directories, overlapping or out-of-range images,
non-disparity MPOs, unsupported packings and unindexed trailing JPEG data are refused with a message.
Lossless JPEG (SOF3/7/11/15) is currently refused: the installed picture decoder is not a verification path for it.
A correction of a picture without a mark whose views are shown at half size (a packing the person chose, side by side or
top and bottom, on a frame of a single picture's shape, or their word "Half size views"; row 747) is refused with that
reason, the file and the choice untouched: sTER holds only the eye order (section 3.6 above), and the descriptor written
into a JPEG that had none sets no half size flag, so the saved file would show each view squeezed. Full size views save
as before.
This is not a JPS restriction or a need for DQT; APP3 insertion itself has no DQT dependency.
Symbolic links are refused. A file the caller has no permission to write (`faccessat()` with `AT_EACCESS`) is refused with that
reason, although replacing it by rename needs only its folder: read-only is the person's mark on the file. A hard-link path is atomically replaced; other hard links retain the original inode.
A file that was written while the choice kept for it could not be removed (the store cannot be written) gives `success` with an `error`: the file is not rolled back, the picture is shown with both until the choice is removed, and the caller tells the person so.
The operation keeps the file contents and metadata in memory; it targets photographs, not arbitrarily large data streams.

A PNG goes through the same transaction: only its sTER chunk changes, the candidate is read back and shown through the
ordinary loader, and its eyes must be the chosen eyes before the rename.

`picturesavetest` checks layout/order read-back, the JPS and MPO fields independently, every byte outside the descriptor,
progressive scans, refusal without file changes, and consumption of the legacy swap attribute; for PNG, both modes, a
padded marked pair, every chunk but sTER kept in its order with the bytes after IEND, each refusal with its reason and
the file and stored choice untouched, and the width refusal in the ten languages (its own chunk writer and parser are
the oracle). `filechoiceqmltest` drives every refusal through the menu.
