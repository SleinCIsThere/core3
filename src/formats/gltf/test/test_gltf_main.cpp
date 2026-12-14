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

//formats/gltf/test/test_gltf_main.cpp

#include "types/container/buffer.hpp"
#include "types/container/string.hpp"

namespace oxc { namespace c {
	#include "formats/gltf/gltf.h"
	#include "formats/json/json_tree.h"
	#include "types/test/test.h"
	#include "types/container/test/basic_alloc.h"
} }

using namespace oxc::c;

static void checkMalformed(Test *test) {

	struct Row {
		const C8 *name;
		U32 word, value, subId;
	};

	const Row cases[] = {
		{ "magic", 0, 0, 1 },
		{ "version", 1, 1, 2 },
		{ "total length", 2, 24, 3 },
		{ "incomplete chunk header", 6, 0, 4 },
		{ "unaligned JSON", 3, 3, 5 },
		{ "BIN exceeds container", 6, 8, 6 },
		{ "BIN before JSON", 4, EGltfChunk_Bin, 7 },
		{ "empty JSON", 3, 0, 8 },
		{ "second JSON", 7, EGltfChunk_Json, 9 }
	};

	for(const Row &row : cases) {

		U32 words[] = { GLB_MAGIC, 2, 36, 4, EGltfChunk_Json, 0x20207D7B, 4, EGltfChunk_Bin, 0x64636261 };
		words[row.word] = row.value;
		const auto file = Buffer_createRefConst(words, sizeof(words));
		GltfChunks out{};
		Error err{};

		Test_assert(test, row.name, !Gltf_readGlb(file, &out, &err) && err.genericError == EGenericError_InvalidParameter &&
			!err.paramId && err.errorSubId == row.subId && !out.json.ptr && !out.bin.ptr
		);
	}
}

static void checkAccessors(Test *t) {

	Test_setModule(t, "glTF accessors");

	const auto text = oxc::StringView(
		R"({"buffers":[{"byteLength":64}],"bufferViews":[{"buffer":0,"byteOffset":4,"byteLength":60,"byteStride":24}],)"
		R"("accessors":[{"bufferView":0,"byteOffset":12,"componentType":5126,"type":"VEC3","count":2}]})"
	);

	JsonDoc doc{};
	JsonReadOptions options{};

	if(!Test_assert(t, "document", JsonDoc_read(text.handle(), &options, 64, t->alloc, &doc, &t->err)))
		return;

	const U8 data[64]{};
	const auto file = Buffer_createRefConst(data, sizeof(data));
	GltfAccessor view{};
	Test_assert(t, "interleaved normal", Gltf_readAccessor(&doc, 0, &file, 1, &view, nullptr) &&
		view.bytes.ptr == data + 16 && Buffer_length(view.bytes) == 36 && view.count == 2 && view.byteOffset == 12 &&
		view.componentType == EGltfComponent_F32 && view.rows == 3 && view.columns == 1 && view.stride == 24 && view.hasStride
	);

	Error err{};
	Test_assert(t, "null document", !Gltf_readAccessor(nullptr, 0, &file, 1, &view, &err) &&
		err.genericError == EGenericError_NullPointer && err.paramId == 0 && !err.errorSubId
	);

	Test_assert(t, "null buffers", !Gltf_readAccessor(&doc, 0, nullptr, 1, &view, &err) &&
		err.genericError == EGenericError_NullPointer && err.paramId == 2 && !err.errorSubId
	);

	Test_assert(t, "null output", !Gltf_readAccessor(&doc, 0, &file, 1, nullptr, &err) &&
		err.genericError == EGenericError_NullPointer && err.paramId == 4 && !err.errorSubId
	);

	const auto truncated = Buffer_createRefConst(data, sizeof(data) - 1);
	Test_assert(t, "short buffer", !Gltf_readAccessor(&doc, 0, &truncated, 1, &view, &err) &&
		err.genericError == EGenericError_InvalidParameter && err.paramId == 0 && err.errorSubId == 6 && view.count == 2
	);

	JsonDoc_free(&doc, t->alloc);
}

static void checkRanges(Test *t) {

	const auto text = oxc::StringView(
		R"({"buffers":[{"byteLength":24}],"bufferViews":[)"
			R"({"buffer":0,"byteLength":23},)"
			R"({"buffer":0,"byteLength":24,"byteStride":8},)"
			R"({"buffer":0,"byteOffset":4,"byteLength":21},)"
			R"({"buffer":1,"byteLength":12})"
		R"(],"accessors":[)"
			R"({"bufferView":0,"componentType":5121,"normalized":true,"type":"MAT3","count":2},)"
			R"({"bufferView":0,"componentType":5123,"type":"SCALAR","byteOffset":4,"count":9},)"
			R"({"bufferView":0,"componentType":5121,"type":"MAT3","byteOffset":4,"count":2},)"
			R"({"bufferView":0,"componentType":5123,"type":"SCALAR","byteOffset":1,"count":1},)"
			R"({"bufferView":1,"componentType":5126,"type":"VEC3","count":1},)"
			R"({"bufferView":2,"componentType":5126,"type":"VEC3","count":1},)"
			R"({"bufferView":0,"componentType":5126,"type":"VEC3","count":1,"normalized":true},)"
			R"({"bufferView":0,"componentType":5126,"type":"VEC3","count":1,"sparse":{}},)"
			R"({"bufferView":0,"componentType":5125,"type":"SCALAR","count":4294967294},)"
			R"(false,{"bufferView":4},{"bufferView":3},)"
			R"({"bufferView":0,"componentType":5124,"type":"SCALAR","count":1},)"
			R"({"bufferView":0,"componentType":5125,"type":"SCALAR","count":0},)"
			R"({"bufferView":0,"componentType":5125,"type":"VEC5","count":1})"
		R"(]})"
	);

	JsonDoc doc{};
	JsonReadOptions options{};

	if(!Test_assert(t, "layout document", JsonDoc_read(text.handle(), &options, 128, t->alloc, &doc, &t->err)))
		return;

	const U8 data[24]{};
	const auto file = Buffer_createRefConst(data, sizeof(data));
	GltfAccessor view{};
	Test_assert(t, "last column without padding", Gltf_readAccessor(&doc, 0, &file, 1, &view, &t->err) &&
		view.bytes.ptr == data && Buffer_length(view.bytes) == 23 && view.columnStride == 4 && view.stride == 12 &&
		view.normalized && view.columns == 3 && view.rows == 3 && !view.hasStride
	);

	Test_assert(t, "tight indices", Gltf_readAccessor(&doc, 1, &file, 1, &view, &t->err) &&
		view.bytes.ptr == data + 4 && Buffer_length(view.bytes) == 18 && view.stride == 2 && !view.normalized
	);

	struct Row {
		const C8 *name;
		U32 index, buffers, param, subId;
	};

	const Row cases[] = {
		{ "missing accessor", 15, 1, 1, 0 },
		{ "non-object accessor", 9, 1, 0, 1 },
		{ "sparse", 7, 1, 0, 2 },
		{ "missing view", 10, 1, 0, 3 },
		{ "undeclared buffer", 11, 1, 0, 4 },
		{ "missing buffer", 0, 0, 2, 5 },
		{ "view exceeds file", 5, 1, 0, 7 },
		{ "unknown component", 12, 1, 0, 8 },
		{ "empty accessor", 13, 1, 0, 9 },
		{ "unknown type", 14, 1, 0, 10 },
		{ "normalized float", 6, 1, 0, 11 },
		{ "misaligned component", 3, 1, 0, 12 },
		{ "stride shorter than vector", 4, 1, 0, 13 },
		{ "matrix exceeds view", 2, 1, 0, 14 },
		{ "large count", 8, 1, 0, 14 }
	};

	for(const Row &row : cases) {

		Error err{};
		Test_assert(t, row.name, !Gltf_readAccessor(&doc, row.index, &file, row.buffers, &view, &err) &&
			err.genericError == EGenericError_InvalidParameter && err.paramId == row.param && err.errorSubId == row.subId &&
			view.bytes.ptr == data + 4
		);
	}

	JsonDoc_free(&doc, t->alloc);
}

static void checkViews(Test *t) {

	Test_setModule(t, "glTF buffer views");

	const auto text = oxc::StringView(
		R"({"buffers":[{"byteLength":12},{"byteLength":9}],"bufferViews":[)"
			R"({"buffer":1,"byteOffset":3,"byteLength":6},)"
			R"({"buffer":1,"byteLength":8,"byteStride":4},)"
			R"(false,{"buffer":2,"byteLength":4},{"buffer":0,"byteLength":4},)"
			R"({"buffer":1,"byteOffset":3,"byteLength":7},{"buffer":1,"byteLength":8,"byteStride":0},)"
			R"({"buffer":1,"byteLength":8,"byteStride":6},{"buffer":1,"byteLength":8,"byteStride":256})"
		R"(]})"
	);

	JsonDoc doc{};
	JsonReadOptions options{};

	if(!Test_assert(t, "document", JsonDoc_read(text.handle(), &options, 64, t->alloc, &doc, &t->err)))
		return;

	const U8 data[12]{};
	const auto file = Buffer_createRefConst(data, sizeof(data));
	const Buffer buffers[] = { Buffer_createRefConst(data, 8), file };
	GltfBufferView view{};
	Test_assert(t, "image bytes exclude padding", Gltf_readBufferView(&doc, 0, buffers, 2, &view, nullptr) &&
		view.bytes.ptr == data + 3 && Buffer_length(view.bytes) == 6 && view.byteOffset == 3 && !view.byteStride
	);

	Test_assert(t, "strided view", Gltf_readBufferView(&doc, 1, buffers, 2, &view, &t->err) &&
		view.bytes.ptr == data && Buffer_length(view.bytes) == 8 && !view.byteOffset && view.byteStride == 4
	);

	Error err{};
	Test_assert(t, "null document", !Gltf_readBufferView(nullptr, 0, buffers, 2, &view, &err) &&
		err.genericError == EGenericError_NullPointer && !err.paramId && !err.errorSubId
	);

	Test_assert(t, "null buffers", !Gltf_readBufferView(&doc, 0, nullptr, 2, &view, &err) &&
		err.genericError == EGenericError_NullPointer && err.paramId == 2 && !err.errorSubId
	);

	Test_assert(t, "null output", !Gltf_readBufferView(&doc, 0, buffers, 2, nullptr, &err) &&
		err.genericError == EGenericError_NullPointer && err.paramId == 4 && !err.errorSubId
	);

	struct Row {
		const C8 *name;
		U32 index, buffers, param, subId;
	};

	const Row cases[] = {
		{ "missing view", 9, 2, 1, 0 },
		{ "non-object view", 2, 2, 0, 3 },
		{ "undeclared buffer", 3, 2, 0, 4 },
		{ "missing buffer", 0, 1, 2, 5 },
		{ "short buffer", 4, 2, 0, 6 },
		{ "view enters padding", 5, 2, 0, 7 },
		{ "zero stride", 6, 2, 0, 15 },
		{ "unaligned stride", 7, 2, 0, 17 },
		{ "excessive stride", 8, 2, 0, 16 }
	};

	for(const Row &row : cases)
		Test_assert(t, row.name, !Gltf_readBufferView(&doc, row.index, buffers, row.buffers, &view, &err) &&
			err.genericError == EGenericError_InvalidParameter && err.paramId == row.param && err.errorSubId == row.subId &&
			view.bytes.ptr == data && view.byteStride == 4
		);

	JsonDoc_free(&doc, t->alloc);
}

OXC3_TEST_MAIN(formats_gltf) {

	const Allocator alloc = BasicAllocator_instance;
	Test t{};
	t.alloc = &alloc;
	Test_setModule(&t, "GLB");

	const U32 words[] = {
		GLB_MAGIC, 2, 36, 4, EGltfChunk_Json, 0x20207D7B, 4, EGltfChunk_Bin, 0x64636261
	};

	const auto file = Buffer_createRefConst(words, sizeof(words));
	GltfChunks chunks{};

	Test_assert(&t, "JSON and BIN", Gltf_readGlb(file, &chunks, nullptr) &&
		chunks.json.ptr == file.ptr + 20 && Buffer_length(chunks.json) == 4 &&
		chunks.bin.ptr == file.ptr + 32 && Buffer_length(chunks.bin) == 4
	);

	const U32 json[] = { GLB_MAGIC, 2, 24, 4, EGltfChunk_Json, 0x20207D7B };
	const auto text = Buffer_createRefConst(json, sizeof(json));
	Test_assert(&t, "no BIN", Gltf_readGlb(text, &chunks, &t.err) && chunks.json.ptr == text.ptr + 20 && !chunks.bin.ptr);

	U32 extra[] = {
		GLB_MAGIC, 2, 44, 4, EGltfChunk_Json, 0x20207D7B, 0, 123, 4, 456, 0
	};

	const auto extended = Buffer_createRefConst(extra, sizeof(extra));
	Test_assert(&t, "unknown chunks", Gltf_readGlb(extended, &chunks, &t.err) && !chunks.bin.ptr);

	extra[9] = EGltfChunk_Bin;
	Error err{};
	Test_assert(&t, "late BIN", !Gltf_readGlb(extended, &chunks, &err) &&
		err.genericError == EGenericError_InvalidParameter && err.paramId == 0 && err.errorSubId == 10 &&
		chunks.json.ptr == extended.ptr + 20 && !chunks.bin.ptr
	);

	Test_assert(&t, "null file", !Gltf_readGlb({}, &chunks, &err) &&
		err.genericError == EGenericError_NullPointer && !err.paramId && !err.errorSubId
	);

	Test_assert(&t, "null output", !Gltf_readGlb(file, nullptr, &err) &&
		err.genericError == EGenericError_NullPointer && err.paramId == 1 && !err.errorSubId
	);

	Test_assert(&t, "short header", !Gltf_readGlb(Buffer_createRefConst(words, 19), &chunks, &err) &&
		err.genericError == EGenericError_InvalidParameter && err.paramId == 0 && err.errorSubId == 0
	);

	checkMalformed(&t);
	checkAccessors(&t);
	checkRanges(&t);
	checkViews(&t);

	BasicAllocator_checkLeakedMem(&t);
	return Test_end(&t);
}
