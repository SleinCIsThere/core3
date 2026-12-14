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

//formats/gltf/accessor.c

#include "formats/gltf/gltf.h"
#include "formats/json/json_tree.h"
#include "types/base/string_read_helper.h"

static const JsonValue *Gltf_item(const JsonDoc *doc, const C8 *key, U32 index) {

	const JsonValue *array = JsonDoc_member(doc, JsonDoc_root(doc), key);

	if(!array || array->type != EJsonType_Array || index >= array->count)
		return NULL;

	const JsonValue *item = JsonDoc_first(doc, array);

	for(U32 i = 0; i < index; ++i)
		item = JsonDoc_next(doc, item);

	return item;
}

static U32 Gltf_number(const JsonValue *value, U32 absent) {

	if(!value)
		return absent;

	if(value->type != EJsonType_Number || !value->isWhole || value->isUnsigned || value->whole < 0 || value->whole >= U32_MAX)
		return U32_MAX;

	return (U32) value->whole;
}

static U32 Gltf_componentSize(U32 type) {
	switch(type) {
		case EGltfComponent_I8:
		case EGltfComponent_U8: return 1;
		case EGltfComponent_I16:
		case EGltfComponent_U16: return 2;
		case EGltfComponent_U32:
		case EGltfComponent_F32: return 4;
		default: return 0;
	}
}

static Bool Gltf_shape(const JsonValue *type, GltfAccessor *out) {

	if(!type || type->type != EJsonType_String)
		return false;

	static const C8 *const names[] = { "SCALAR", "VEC2", "VEC3", "VEC4", "MAT2", "MAT3", "MAT4" };

	for(U8 i = 0; i < sizeof(names) / sizeof(*names); ++i)
		if(CharString_equalsCStringSensitive(&type->string, names[i])) {
			out->rows = i < 4 ? i + 1 : i - 2;
			out->columns = i < 4 ? 1 : out->rows;
			return true;
		}

	return false;
}

static Bool Gltf_resolveView(
	const JsonDoc *doc,
	const JsonValue *view,
	const Buffer *buffers,
	U32 bufferCount,
	GltfBufferView *out,
	Error *e_rr
) {

	Bool s_uccess = true;

	if(!view || view->type != EJsonType_Object)
		retError(clean, Error_invalidParameter(0, 3, "Gltf_resolveView()::doc needs a buffer view"));

	const U32 source = Gltf_number(JsonDoc_member(doc, view, "buffer"), U32_MAX);
	const JsonValue *file = Gltf_item(doc, "buffers", source);

	if(!file || file->type != EJsonType_Object)
		retError(clean, Error_invalidParameter(0, 4, "Gltf_resolveView()::doc needs a buffer declaration"));

	if(source >= bufferCount || !buffers[source].ptr)
		retError(clean, Error_invalidParameter(2, 5, "Gltf_resolveView()::buffers is missing the selected buffer"));

	const U32 length = Gltf_number(JsonDoc_member(doc, file, "byteLength"), U32_MAX);
	const U32 base = Gltf_number(JsonDoc_member(doc, view, "byteOffset"), 0);
	const U32 size = Gltf_number(JsonDoc_member(doc, view, "byteLength"), U32_MAX);

	if(length == U32_MAX || length > Buffer_length(buffers[source]))
		retError(clean, Error_invalidParameter(0, 6, "Gltf_resolveView()::doc has an invalid buffer length"));

	if(!size || base > length || length - base < size)
		retError(clean, Error_invalidParameter(0, 7, "Gltf_resolveView()::doc has an invalid buffer view"));

	const JsonValue *stride = JsonDoc_member(doc, view, "byteStride");
	const U32 step = Gltf_number(stride, 0);

	if(stride && !step)
		retError(clean, Error_invalidParameter(0, 15, "Gltf_resolveView()::doc has a zero stride"));

	if(step > 252)
		retError(clean, Error_invalidParameter(0, 16, "Gltf_resolveView()::doc has an invalid stride"));

	if(step % 4)
		retError(clean, Error_invalidParameter(0, 17, "Gltf_resolveView()::doc has an unaligned stride"));

	*out = (GltfBufferView) {
		.bytes = Buffer_createRefConst(buffers[source].ptr + base, size),
		.byteOffset = base,
		.byteStride = step
	};

clean:
	return s_uccess;
}

Bool Gltf_readBufferView(
	const JsonDoc *doc,
	U32 index,
	const Buffer *buffers,
	U32 bufferCount,
	GltfBufferView *out,
	Error *e_rr
) {

	Bool s_uccess = true;

	if(!doc)
		retError(clean, Error_nullPointer(0, "Gltf_readBufferView()::doc is required"));

	if(!buffers)
		retError(clean, Error_nullPointer(2, "Gltf_readBufferView()::buffers is required"));

	if(!out)
		retError(clean, Error_nullPointer(4, "Gltf_readBufferView()::out is required"));

	const JsonValue *view = Gltf_item(doc, "bufferViews", index);

	if(!view)
		retError(clean, Error_invalidParameter(1, 0, "Gltf_readBufferView()::index is outside the view array"));

	gotoIfError3(clean, Gltf_resolveView(doc, view, buffers, bufferCount, out, e_rr));

clean:
	return s_uccess;
}

Bool Gltf_readAccessor(
	const JsonDoc *doc,
	U32 index,
	const Buffer *buffers,
	U32 bufferCount,
	GltfAccessor *out,
	Error *e_rr
) {

	Bool s_uccess = true;
	GltfAccessor result = (GltfAccessor) { 0 };

	if(!doc)
		retError(clean, Error_nullPointer(0, "Gltf_readAccessor()::doc is required"));

	if(!buffers)
		retError(clean, Error_nullPointer(2, "Gltf_readAccessor()::buffers is required"));

	if(!out)
		retError(clean, Error_nullPointer(4, "Gltf_readAccessor()::out is required"));

	const JsonValue *a = Gltf_item(doc, "accessors", index);

	if(!a)
		retError(clean, Error_invalidParameter(1, 0, "Gltf_readAccessor()::index is outside the accessor array"));

	if(a->type != EJsonType_Object)
		retError(clean, Error_invalidParameter(0, 1, "Gltf_readAccessor()::doc has a non-object accessor"));

	if(JsonDoc_member(doc, a, "sparse"))
		retError(clean, Error_invalidParameter(0, 2, "Gltf_readAccessor()::doc has a sparse accessor"));

	result.bufferView = Gltf_number(JsonDoc_member(doc, a, "bufferView"), U32_MAX);
	const JsonValue *item = Gltf_item(doc, "bufferViews", result.bufferView);
	GltfBufferView view = (GltfBufferView) { 0 };
	gotoIfError3(clean, Gltf_resolveView(doc, item, buffers, bufferCount, &view, e_rr));

	const U32 component = Gltf_number(JsonDoc_member(doc, a, "componentType"), U32_MAX);
	const U32 unit = Gltf_componentSize(component);
	const JsonValue *normalized = JsonDoc_member(doc, a, "normalized");
	result.count = Gltf_number(JsonDoc_member(doc, a, "count"), 0);

	if(!unit)
		retError(clean, Error_invalidParameter(0, 8, "Gltf_readAccessor()::doc has an unknown component type"));

	if(!result.count || result.count == U32_MAX)
		retError(clean, Error_invalidParameter(0, 9, "Gltf_readAccessor()::doc has an invalid accessor count"));

	if(!Gltf_shape(JsonDoc_member(doc, a, "type"), &result))
		retError(clean, Error_invalidParameter(0, 10, "Gltf_readAccessor()::doc has an unknown accessor type"));

	if(normalized && (normalized->type != EJsonType_Bool || (normalized->boolean && unit == 4)))
		retError(clean, Error_invalidParameter(0, 11, "Gltf_readAccessor()::doc has invalid normalization"));

	result.componentType = (EGltfComponent) component;
	result.normalized = normalized && normalized->boolean;

	//Matrix columns start on four-byte boundaries. The last column needs no trailing padding.

	const U32 column = unit * result.rows;
	const U32 align = result.columns > 1 ? 4 : unit;
	const U32 pitch = result.columns > 1 ? (column + 3) & ~3u : column;
	const U32 offset = Gltf_number(JsonDoc_member(doc, a, "byteOffset"), 0);
	const U64 size = Buffer_length(view.bytes);
	result.byteOffset = offset;
	result.columnStride = (U8) pitch;
	result.hasStride = view.byteStride != 0;
	result.stride = result.hasStride ? view.byteStride : pitch * result.columns;

	if(view.byteOffset % align || offset % align)
		retError(clean, Error_invalidParameter(0, 12, "Gltf_readAccessor()::doc has a misaligned offset"));

	if(result.stride < pitch * result.columns)
		retError(clean, Error_invalidParameter(0, 13, "Gltf_readAccessor()::doc has an invalid stride"));

	const U64 span = (U64) (result.count - 1) * result.stride + (result.columns - 1) * pitch + column;

	if(offset > size || size - offset < span)
		retError(clean, Error_invalidParameter(0, 14, "Gltf_readAccessor()::doc has an accessor outside its view"));

	result.bytes = Buffer_createRefConst(view.bytes.ptr + offset, span);
	*out = result;

clean:
	return s_uccess;
}
