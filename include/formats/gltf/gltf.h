/* OxC3(Oxsomi core 3), a general framework and toolset for cross-platform applications.
*  Copyright (C) 2023 - 2026 Oxsomi / Nielsbishere (Niels Brunekreef)
*
*  This program is free software: you can redistribute it and/or modify
*  it under the terms of the GNU General Public License as published by
*  the Free Software Foundation, either version 3 of the License, or
*  (at your option) any later version.
*
*  This program is distributed in the hope that it will be useful,
*  but WITHOUT ANY WARRANTY; without even the implied warranty of
*  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
*  GNU General Public License for more details.
*
*  You should have received a copy of the GNU General Public License
*  along with this program. If not, see https://github.com/Oxsomi/core3/blob/main/LICENSE.
*  Be aware that GPL3 requires closed source products to be GPL3 too if released to the public.
*  To prevent this a separate license will have to be requested at contact@osomi.net for a premium;
*  This is called dual licensing.
*/

//formats/gltf/gltf.h

#pragma once
#include "types/base/buffer_base.h"
#include "types/base/c8.h"

#ifdef __cplusplus
	extern "C" {
#endif

typedef struct Error Error;
typedef struct JsonDoc JsonDoc;

static const U32 GLB_MAGIC = C8x4('g', 'l', 'T', 'F');

typedef enum EGltfChunk {
	EGltfChunk_Json = C8x4('J', 'S', 'O', 'N'),
	EGltfChunk_Bin  = C8x4('B', 'I', 'N', '\0')
} EGltfChunk;

//Both chunks borrow the file bytes, padding included.
//A missing BIN has a null buffer.
typedef struct GltfChunks {
	Buffer json;
	Buffer bin;
} GltfChunks;

//Checks a GLB 2.0 container and returns its chunks. The caller parses the JSON separately.
//On failure the output is unchanged.
Bool Gltf_readGlb(Buffer file, GltfChunks *out, Error *e_rr);

//A buffer view borrows its complete byte range. byteOffset has already been applied.
//byteStride is zero when the document omits it.
typedef struct GltfBufferView {
	Buffer bytes;
	U32 byteOffset;
	U32 byteStride;
} GltfBufferView;

//Resolve a view independently of any accessor, for example to read an embedded image.
//Supply buffers in document order. Only the selected buffer needs to be present.
Bool Gltf_readBufferView(
	const JsonDoc *doc,
	U32 index,
	const Buffer *buffers,
	U32 bufferCount,
	GltfBufferView *out,
	Error *e_rr
);

typedef enum EGltfComponent {
	EGltfComponent_I8  = 5120,
	EGltfComponent_U8  = 5121,
	EGltfComponent_I16 = 5122,
	EGltfComponent_U16 = 5123,
	EGltfComponent_U32 = 5125,
	EGltfComponent_F32 = 5126
} EGltfComponent;

//Dense glTF 2.0 data in file order. The borrowed byte range ends with the last component.
//The range starts at byteOffset within the view.
//An element starts at i * stride. A matrix column starts a further j * columnStride bytes in.
typedef struct GltfAccessor {
	Buffer bytes;
	U32 count;
	U32 stride;
	U32 bufferView;
	U32 byteOffset;
	EGltfComponent componentType;
	U8 rows;
	U8 columns;
	U8 columnStride;
	Bool normalized;
	Bool hasStride;
	U8 padding[3];
} GltfAccessor;

//The caller supplies resolved buffers in document order. Only the referenced buffer needs to be present.
//Checks the declared buffer, view and accessor ranges. Sparse or implicit arrays have no dense view.
//The caller checks the element type and stride against its use and reads components without assuming pointer alignment.
Bool Gltf_readAccessor(
	const JsonDoc *doc,
	U32 index,
	const Buffer *buffers,
	U32 bufferCount,
	GltfAccessor *out,
	Error *e_rr
);

#ifdef __cplusplus
	}
#endif
