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

//formats/gltf/glb.c

#include "formats/gltf/gltf.h"
#include "types/base/error.h"

Bool Gltf_readGlb(Buffer file, GltfChunks *out, Error *e_rr) {

	Bool s_uccess = true;
	Buffer cursor = Buffer_createRefFromBuffer(file, true);
	GltfChunks chunks = (GltfChunks) { 0 };
	U32 magic = 0, version = 0, length = 0, index = 0;

	if(!file.ptr)
		retError(clean, Error_nullPointer(0, "Gltf_readGlb()::file is required"));

	if(!out)
		retError(clean, Error_nullPointer(1, "Gltf_readGlb()::out is required"));

	if(Buffer_length(file) < 20)
		retError(clean, Error_invalidParameter(0, 0, "Gltf_readGlb()::file needs a header and a JSON chunk"));

	gotoIfError3(clean, Buffer_consumeU32(&cursor, &magic, e_rr));
	gotoIfError3(clean, Buffer_consumeU32(&cursor, &version, e_rr));
	gotoIfError3(clean, Buffer_consumeU32(&cursor, &length, e_rr));

	if(magic != GLB_MAGIC)
		retError(clean, Error_invalidParameter(0, 1, "Gltf_readGlb()::file has an invalid magic number"));

	if(version != 2)
		retError(clean, Error_invalidParameter(0, 2, "Gltf_readGlb()::file requires GLB version 2"));

	if(length != Buffer_length(file))
		retError(clean, Error_invalidParameter(0, 3, "Gltf_readGlb()::file length differs from its header"));

	while(Buffer_length(cursor)) {

		U32 size = 0, type = 0;

		if(Buffer_length(cursor) < 8)
			retError(clean, Error_invalidParameter(0, 4, "Gltf_readGlb()::file ends inside a chunk header"));

		gotoIfError3(clean, Buffer_consumeU32(&cursor, &size, e_rr));
		gotoIfError3(clean, Buffer_consumeU32(&cursor, &type, e_rr));

		if(size & 3)
			retError(clean, Error_invalidParameter(0, 5, "Gltf_readGlb()::file has an unaligned chunk length"));

		if(size > Buffer_length(cursor))
			retError(clean, Error_invalidParameter(0, 6, "Gltf_readGlb()::file ends inside a chunk"));

		if(!index) {
			if(type != EGltfChunk_Json)
				retError(clean, Error_invalidParameter(0, 7, "Gltf_readGlb()::file must start with JSON"));

			if(!size)
				retError(clean, Error_invalidParameter(0, 8, "Gltf_readGlb()::file has an empty JSON chunk"));

			chunks.json = Buffer_createRefConst(cursor.ptr, size);
		}
		else if(type == EGltfChunk_Json)
			retError(clean, Error_invalidParameter(0, 9, "Gltf_readGlb()::file repeats the JSON chunk"));
		else if(type == EGltfChunk_Bin) {
			if(index != 1)
				retError(clean, Error_invalidParameter(0, 10, "Gltf_readGlb()::file can only have BIN as its second chunk"));
			chunks.bin = Buffer_createRefConst(cursor.ptr, size);
		}

		gotoIfError3(clean, Buffer_offset(&cursor, size, e_rr));
		++index;
	}

	*out = chunks;

clean:
	return s_uccess;
}
