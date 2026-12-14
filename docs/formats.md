# OxC3 formats (id: 0x1C33)

OxC3 formats reads and writes files: the third party formats an application meets (images, meshes, audio) and
OxC3's own binary formats, which the runtime, the shader compiler and the CLI are built on.

This page is a map, not a reference. The API of a format is its header under `include/formats/<format>/` (plus the
C++ wrappers `bmp.hpp`, `hdr.hpp`, `obj.hpp`, `ply.hpp` and `oiSH.hpp`), and the byte layout of OxC3's own formats is
its spec under [file/](file/). How complete each format is (read, write, encryption, known gaps) is kept in one place,
the [Formats table in STATUS.md](../STATUS.md#formats).

## How the formats behave

- **Streams in, streams out.** The codecs take a stream and produce one, rather than a whole file in memory. A
  reader that has to unpack (HDR's RLE scanlines, a mesh's faces) hands the result on in pieces, so a large file
  is never held whole twice. A convenience wrapper that does materialize a buffer says so.
- **Refused, not repaired.** A file outside what a reader supports fails with an error naming why, rather than
  loading as something close to it.
- **Limits are checked before allocating.** Headers claiming sizes no real file has are rejected up front.
- **Offsets move only on success.** A writer that takes its offset by pointer advances it only when the whole write
  succeeds, the size-only call without a stream included, so a caller can retry or report from where it started.

## Third party formats

| Area | Formats | What they are for |
| --- | --- | --- |
| Images | BMP, DDS, HDR, JPEG | BMP for 8-bit BGRA dumps; DDS for GPU ready textures in the modern DXGI formats, block compressed BC4 to BC7 included; HDR (Radiance RGBE) for environment captures in linear radiance; JPEG for photographs: baseline T.81 decode with 1x to 8x scaling, see the JPEG section below |
| Meshes | OBJ, PLY | Both read into and write out of the flat mesh form in `types/mesh`: a position, a packed normal and a uv per vertex, and a triangle list. PLY is ASCII or binary in either byte order. A binary PLY with a fixed stride vertex element can also be read on a `JobQueue` (`Ply_readParallel`), splitting the vertex and face records into chunks that decode in parallel and merge into the same bytes `Ply_read` would have produced; ascii, `ComputeNormals`, `QuantizePositions` and a few header shapes a BLAS source rarely has stay on the single pass |
| Audio | WAV, FLAC | Wave audio, its chunks found by walking the file through a stream rather than loading it whole. FLAC: framing only, see below |
| Container | GLB 2.0 | Borrow the JSON and optional binary chunks of a binary glTF file |
| Data | Text index | In-memory inverted index over U64-keyed documents the application already holds: token, phrase and prefix search with positions, Unicode case-folded. Not a file format; the index is rebuilt from the documents at open. See [file/text_index.md](file/text_index.md) |
| Data | JSON | RFC 8259: a pull reader over a text, a tree in one allocation, and a writer into a `CharString` |

A mesh file may carry more per vertex properties than the flat form holds. Those are parsed past and dropped, so
reading and writing a file back gives its geometry, not the file.

### Binary glTF

`Gltf_readGlb` checks the [GLB 2.0 container](https://registry.khronos.org/glTF/specs/2.0/glTF-2.0.html#glb-file-format-specification).
It requires JSON first and accepts an optional BIN second. It skips unknown chunks after checking their lengths.
Both returned views include padding and borrow the input bytes. Keep the file alive while reading them.
Parse the JSON separately with `JsonDoc_read`. A valid container alone says nothing about the document inside.

`Gltf_readBufferView` takes the document and resolved buffers in file order. It borrows the entire declared view,
excluding any surrounding padding. For an embedded image, pass its view to the decoder for the declared media type.
A nonzero byte stride denotes interleaved data and is invalid for images.

`Gltf_readAccessor` uses the same range checks. It checks a dense accessor's component
type, dimensions, alignment, stride and byte range against the buffer view and the declared and supplied lengths.
The result borrows the bytes through the last component, including any gaps between elements or matrix columns.
The caller checks the intended use, such as vertex or index data. Sparse accessors require separate expansion.

### JSON

`json_reader.h` pulls tokens over a text, unescaping into a scratch the caller supplies. `json_tree.h` reads a
document into one allocation of values that outlive the text, and `json_writer.h` writes one into a `CharString`.
In a tree, `JsonDoc_member` finds a member by name, `JsonDoc_raw` returns a value's text and `JsonDoc_hex` decodes
a string that `JsonWriter_hex` wrote. Nesting is limited to 64 levels, the caller caps the value count, strings
must be valid UTF-8, and a member name may not repeat. Of the read options, `zeroBytes` allows `\u0000` and
`anyNumber` reads a number no `F64` holds as 0.
An OBJ tags its triangles with a material and can name the library it lives in. `Obj_readEx` hands back the
material names in triangle-word order and the `mtllib` names, refused when they escape the directory, are
absolute or carry control bytes and never opened here. `Mtl_read` reads a `.mtl` into named records of scalar
parameters and `map_*` texture reference names, and `Mtl_resolveIndices` maps an OBJ's names onto those records.

## Decoding

`formats/decode` picks the decoder for a media format rather than hard-coding one at the call site. It covers the
formats whose samples the application plays (audio now, video later), and it is separate from the readers above:
those parse one format both ways, this one chooses between implementations of many.

- **Probing** (`formats/decode/decode_format.h`): `DecodeFormat_probe` identifies a format from its leading bytes
  and `DecodeFormat_probeStream` reads what it needs from a `StreamRef`. It reads magics only, and an ID3v2 tag is
  skipped so a tagged MP3 and a tagged FLAC get different answers. Identification is not validation: `EDecodeFormat_Unknown`
  is a result, and a recognized format is still fully parsed when it opens.
- **Preference order**: formats with decoders of our own (WAV, MP3, FLAC, PNG, JPEG) use our own code first on
  every platform, so output and behaviour are the same everywhere, and the OS decoder is only a fallback. Formats
  we do not own prefer the OS decoder first, then an extension. `DecodeFormat_backendOrder` spells the order out;
  `DecodeAudio_findBackend` applies it.
- **Audio** (`formats/decode/decode_audio.h`): `DecodeAudio_open` opens a stream (probing it when its format is
  not known) with the backend the order picks, and reports sample rate, channels, duration and frame count.
  Every backend produces interleaved F32 in [-1, 1], read forward with `DecodeAudio_readFrames` (0 frames is the
  end), with `DecodeAudio_seekFrame` where the backend can seek. The WAV backend reads any PCM or float layout
  `WAV_read` accepts and converts per sample with `WAVFile_cvt`. A decoder reports its channel count and does not
  downmix; downmixing to what an audio device takes happens at the audio boundary.
- **Backends** are small const C ABI tables (`DecodeAudioBackend`) with an interface version and a capability
  query. The built-ins are a compile-time table; extension backends will join it through the core3 extension
  registry.

WAV is the only backend so far. MP3, FLAC, PNG, JPEG, MP4 and Matroska are only probed today: the probe already
recognizes them, but opening a recognized format without a backend fails with a clear error.

## JPEG

`formats/jpeg` decodes baseline JPEG (ITU-T T.81 / ISO/IEC 10918-1 baseline system: sequential DCT, 8-bit
precision, 8x8 blocks) into texture ready pixel buffers: gray and YCbCr, sampling factors 1 through 4 (4:4:4,
4:2:2, 4:2:0 and everything else the sampling factors express), restart intervals, FF00 stuffing and JFIF
density. Progressive and extended sequential streams, 12-bit precision and more than three components are
refused rather than approximated.

- **Entry points** (`formats/jpeg/jpeg.h`): `Jpeg_readInfo` walks the markers only as far as the frame header
  and returns dimensions, component count, the texture format the decode will produce and the JFIF density
  converted to pixels per metre; `Jpeg_decode` returns the whole image in one row-packed buffer, RGBA8
  (alpha 255) or R8 for gray, top row first. `Jpeg_decode` refuses a non-empty `pixelsOut`: the caller must
  hand over an empty or null Buffer.
- **Scaled decode** (`scale` 1, 2, 4 or 8): the reduced-size IDCT kernels run instead of the full transform,
  so a 1/8 decode costs about 1/64 of a full one; output size is `ceil(full/scale)` and `JpegInfo` reports
  both the scaled and the full size.
- **Color semantics**: chroma is nearest-neighbor replicated (plain, non-fancy upsampling) and YCbCr to RGB
  uses the spec's integer equations, matching the libjpeg-turbo configuration the goldens come from.
- **Coverage**: 7 generated fixtures (gray, 4:4:4, 4:2:2, 4:2:0, 4:4:0, 4:1:1, restart interval, quality
  30..95) decode at all four scales and compare bit for bit against CRC32C digests taken from the system
  libjpeg-turbo at authoring time, independent of this decoder; hand-built streams pin DC prediction, restart
  reset, DC clamping and the reduced kernels; malformed and unsupported streams are refused with an error
  naming why, and a deterministic mutation pass over the scan bytes is the sanitizer-build tripwire.

## Tags

`formats/tags` reads the metadata tags of the media formats: the common text fields, track and disc numbers,
and embedded cover art. It reads only; writing tags is a rewrite in place rather than a parse and is not covered.

- **Entry points** (`formats/tags/tags.h`): `Tags_read` reads the tags of a stream region, probing the format
  when it is not known; `Tags_readMp3` and `Tags_readFlac` skip the probe. A region with no tag at all is a
  success with an empty `Tags`, so "untagged" is not an error callers have to handle. Fields the format cannot
  carry stay NULL or 0, and the ID3v1 genre table is exposed for pickers (`Tags_id3v1Genre`).
- **MP3**: an ID3v2.3 or ID3v2.4 tag at the start, then ID3v1 at the region end filling only the fields ID3v2
  left unset. ID3v2.2 is refused rather than guessed at. A tag that is present but corrupt (version, sizes past
  the region, truncation) fails, while a single malformed frame is skipped so the rest of the tag survives. A
  v2.4 frame whose synchsafe size has the top bit set ends the frame walk there, keeping the fields read so far.
  The four ID3 text encodings (Latin-1, UTF-16 with either BOM, UTF-16BE, UTF-8) all decode to UTF-8; a
  multi-valued v2.4 field yields its first value. When the 128 ID3v1 trailer bytes overlap an ID3v2 tag, the
  trailer is skipped as corrupt: the ID3v2 result stands alone.
- **FLAC**: the metadata blocks after the `fLaC` magic. `VORBIS_COMMENT` fields map onto the same fields (keys
  case-insensitive, the first entry for a key wins), `PICTURE` blocks fill the picture array, and
  `FlacStreamInfo` optionally reports what `STREAMINFO` says. Other blocks are skipped. A leading ID3v2 tag is
  skipped and the FLAC stream after it is read; its ID3 frames are not merged into the result. `FlacStreamInfo`
  is written only on success: a failed read zeroes it.
- **Text rule**: one rule for all four ID3 encodings and for every text frame, comment and APIC description: the
  same characters are kept whatever the encoding byte says. Kept: printable ASCII plus tab, LF and CR; 0x80-0xFF
  as the Latin-1 code points they name; and every valid Unicode code point above that. Refused, and the frame
  skipped while the read continues: a control character in text, an unpaired surrogate, an odd length in UTF-16,
  invalid UTF-8, and an unknown encoding byte (4 and above). A NUL ends an ID3 text field structurally; a NUL
  inside a Vorbis comment value or FLAC picture description is invalid and refuses that comment or picture. Only
  an allocation failure fails the read.
- **Caps**: 16 MiB per ID3v2 frame or FLAC block, 32 MiB per ID3v2 tag, and `TAGS_MAX_PICTURES` (64) pictures
  per tag. Past a cap: a frame over 16 MiB inside a walkable tag is skipped like a refused frame; a tag over
  32 MiB fails the read; a tag carrying more pictures than the cap keeps the first 64 and the walk goes on.
  A FLAC block length is 24 bits wide, so it cannot pass the block cap.
- **Lifetime**: every string and picture the reader returns was allocated with the caller's allocator and is
  tracked inside the `Tags` struct; `Tags_clear` releases all of it, and a `Tags` that was read may only be
  passed to `Tags_clear`. An absent field is NULL; an absent description inside a present picture is `""`,
  which is static.

## FLAC

`formats/flac` reads the framing of FLAC (Free Lossless Audio Codec) files, per RFC 9639: the stream's STREAMINFO
metadata, each frame's header and the boundaries between frames.

- **Stream info** (`formats/flac/flac.h`): `Flac_parseStreamInfo` reads the 34-byte STREAMINFO payload: block size
  and frame size bounds, sample rate, channels, bits per sample and total samples. It refuses inverted bounds,
  out-of-range fields and a length other than 34.
- **Frame headers**: `Flac_parseFrameHeader` validates a frame header including its CRC-8
  (polynomial 0x07): sync, reserved bit, blocking strategy, sample rate, channel and bit-depth codes and the coded
  frame number, resolving the uncommon block size and sample rate fields when their code asks for them.
- **Frame boundaries**: `Flac_findFrameLength` finds where the frame at the start of
  the buffer ends: the next position that starts a valid frame header and carries the frame's CRC-16 (polynomial
  0x8005) in the two bytes before it, false syncs inside the payload skipped and the end of the data accepted on the
  same CRC-16 test.

## OxC3's own formats

All of them are [oiXX](file/oiXX.md) formats and share its header conventions: a magic number, a version, sized
fields that take the smallest width their values fit, AES-256-GCM encryption where a format allows it, and a
compression field that is reserved but not yet implemented.

| Format | What it holds |
| --- | --- |
| [oiCA](file/oiCA.md) | An archive of files and folders, like a zip. Also what the virtual file system mounts, so an application's resources can ship inside its binary |
| [oiDL](file/oiDL.md) | A list of data entries, strings or buffers. The building block other formats use for their name tables |
| [oiSH](file/oiSH.md) | Compiled shaders: SPIR-V and DXIL binaries per entrypoint, with the reflection a runtime needs to bind and validate them |
| [oiSB](file/oiSB.md) | The layout of a shader buffer (structs, members, offsets), usually embedded in an oiSH |
| [oiSR](file/oiSR.md) | A shader's source level symbols (functions, types, resources, locations), for editor tooling |
| [oiPL](file/oiPL.md) | A pipeline layout without a device: bindings, the push constant range and baked samplers |
| [oiSP](file/oiSP.md) | Pipelines: the state around a shader, recording for each field whether it was proven, supplied or assumed |
| [oiPC](file/oiPC.md) | A device's pipeline cache: the driver's compiled pipelines and their code sizes, for the application to store between runs |
| [oiBC](file/oiBC_chimera.md) | Chimera, a compiled intermediate format. Specification only, not implemented |

`gfx_util` holds the graphics vocabulary several of these store (register types, spaces, bindings), so no format
has to include another to name a value.

Texture formats (the channel layout of a texture's texels) are types rather than a file format, see
[types.md](types.md).

## Inflate

`formats/inflate` is the DEFLATE/zlib decompressor (RFC 1951 and 1950). It is allocation-free: the
caller sizes and owns the output buffer.

- **Entry points** (`formats/inflate/inflate.h`): `Inflate_inflate` takes a raw DEFLATE stream;
  `Inflate_zlib` wraps it with the 2-byte zlib header (method, window, FCHECK, preset dictionary
  refused) and the Adler-32 trailer check.
- **Coverage**: stored, fixed-Huffman and dynamic-Huffman blocks, all code-length encodings (repeat
  16/17/18), canonical table builds with the oversubscribed and incomplete-table rules of the spec
  enforced; a truncated stream, a bad block type, a bad Huffman table or an output that would
  overflow the caller's buffer is an error, not a partial success.
- **Shape**: a 64-bit bit buffer feeds a 9-bit primary Huffman table, with a canonical walk for the
  10..15-bit codes; one table build per dynamic block, the fixed tables once per stream. Matches at
  distance >= 8 copy eight bytes at a time, the whole copy bound-checked once.
- **Checksums**: Adler-32 is verified against the trailer; the check covers the whole output,
  matching zlib's own behaviour. It runs through `Buffer_adler32`, on `I32x4` on SIMD builds and
  portable scalar code elsewhere.

## Trust model

The checksums of the oiXX formats detect corruption, not tampering. oiSH carries a CRC32C over its
contents and a read rejects a mismatch. oiDL reserves a CRC32C or SHA256 hash for compressed and
unencrypted files, but writes and checks none yet, since oiDL has no compression. oiSB serializes no
checksum. All of them are unkeyed, so an edit can recompute them.

Only AES-256-GCM encryption authenticates. An encrypted oiCA authenticates its header as additional data,
and its file table and contents under keys derived from the archive key. Every chunk of an encrypted
oiDL carries its own tag. Outside such encryption nothing is authenticated, and an untrusted oiSH is
never safe to load.

Readers still treat every input as untrusted and bounds check before allocating, because a matching
checksum says nothing about what a file was made to do.

## PNG

`formats/png` is the PNG decoder (RFC 2083 / ISO/IEC 15948). It decodes to a row-packed pixel
buffer in the `ETextureFormatId` the header names, allocated by the passed allocator and freed by
the caller.

- **Entry points** (`formats/png/png.h`): `Png_readInfo` returns dimensions, bit depth, color type,
  interlace, gamma, pHYs and the texture format the decode will produce, from the signature and IHDR
  alone (plus gAMA/pHYs when they precede the first IDAT); it does not decode pixels. `Png_decode`
  returns the whole image in one buffer in that format (`ETextureFormat_R8/RG8/RGBA8` or the 16-bit
  twins, indexed resolved through PLTE), and refuses a `pixelsOut` that already holds data: it must
  be empty or null on entry.
- **Validation**: signature, chunk CRCs, chunk ordering (IHDR first and once, PLTE before the first
  IDAT and never for gray types, tRNS after PLTE for indexed and never for gray-alpha/RGBA, IDAT
  chunks consecutive, IEND last with length 0 and nothing after it), length and value bounds on IHDR
  fields, the legal depth/color-type combinations of the spec, exact tRNS lengths (2 bytes for gray,
  6 for truecolor) with a second tRNS refused, PLTE no longer than 2^bitDepth entries, the inflate
  output size against the expected filtered size, and the zlib stream must use every IDAT byte
  (`Inflate_zlibConsumed`), so data after it is refused. At decode time a palette index at or past
  the PLTE entry count is refused. Unknown critical chunks are an error; unknown ancillary chunks are skipped.
- **Limits**: the filtered image may never exceed 1032 times the total IDAT bytes, since DEFLATE
  expands at most about 1032:1; a tiny hostile file cannot make the decoder request gigabytes of
  pixel and intermediate buffers up front. Larger declarations are refused before any large
  allocation.
- **Coverage**: color types 0/2/3/4/6 at bit depths 1/2/4/8/16, non-interlaced and Adam7 (the seven
  passes are decoded and scattered per the spec's interlace pattern), all five filter types, tRNS
  mapped into the output alpha (gray to R/RG, indexed resolved against the palette, raw-value compare
  for sub-8-bit depths), 16-bit inputs kept 16-bit and sub-byte grays scaled up with the spec's
  0->0 / max->255 replication.
- **Bit-exactness**: 33 generated fixtures (a matrix over depth and color type, plus filter,
  interlace, palette, tRNS, multi-IDAT and ancillary-chunk cases) are compared against the expected
  bytes computed in the committed generator; 48 corrupt files must be refused and 4 header-only
  fixtures pin `Png_readInfo`. A deterministic mutation fuzz pass (single-byte XORs with repaired
  chunk CRCs, over both the compressed IDAT bytes and the filtered stream re-wrapped as stored
  blocks) sends every fixture through the accept and reject paths; it is the tripwire for
  memory-safety regressions under sanitizer builds.
