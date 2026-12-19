#include "AshlarGltf.h"

#include "IImageWrapper.h"
#include "IImageWrapperModule.h"
#include "Modules/ModuleManager.h"

THIRD_PARTY_INCLUDES_START
#define CGLTF_IMPLEMENTATION
#include "ThirdParty/cgltf/cgltf.h"
THIRD_PARTY_INCLUDES_END

namespace
{
	struct FDataGuard
	{
		cgltf_data* Data = nullptr;
		~FDataGuard()
		{
			if (Data)
			{
				cgltf_free(Data);
			}
		}
	};

	const TCHAR* ResultText(cgltf_result Result)
	{
		switch (Result)
		{
		case cgltf_result_data_too_short: return TEXT("the data is too short");
		case cgltf_result_unknown_format: return TEXT("not a glTF or GLB file");
		case cgltf_result_invalid_json: return TEXT("invalid JSON");
		case cgltf_result_invalid_gltf: return TEXT("invalid glTF");
		case cgltf_result_invalid_options: return TEXT("invalid options");
		case cgltf_result_file_not_found: return TEXT("an external file is missing (only GLB and embedded data are supported)");
		case cgltf_result_io_error: return TEXT("I/O error");
		case cgltf_result_out_of_memory: return TEXT("out of memory");
		case cgltf_result_legacy_gltf: return TEXT("glTF 1.0 is not supported");
		default: return TEXT("unknown error");
		}
	}

	bool DecodeImage(const uint8* Data, int64 Size, FAshlarGltfImage& Out)
	{
		IImageWrapperModule& Module = FModuleManager::LoadModuleChecked<IImageWrapperModule>(TEXT("ImageWrapper"));
		const EImageFormat Format = Module.DetectImageFormat(Data, Size);
		if (Format == EImageFormat::Invalid)
		{
			return false;
		}
		const TSharedPtr<IImageWrapper> Wrapper = Module.CreateImageWrapper(Format);
		if (!Wrapper.IsValid() || !Wrapper->SetCompressed(Data, Size) || !Wrapper->GetRaw(ERGBFormat::BGRA, 8, Out.Pixels))
		{
			return false;
		}
		Out.Width = static_cast<int32>(Wrapper->GetWidth());
		Out.Height = static_cast<int32>(Wrapper->GetHeight());
		return Out.Width > 0 && Out.Height > 0;
	}

	/** The column-major 4x4 node matrix applied to a point or a direction (glTF space). */
	FVector3f Transform(const float* M, const float* V, bool bPoint)
	{
		const float W = bPoint ? 1.f : 0.f;
		return FVector3f(
			M[0] * V[0] + M[4] * V[1] + M[8] * V[2] + M[12] * W,
			M[1] * V[0] + M[5] * V[1] + M[9] * V[2] + M[13] * W,
			M[2] * V[0] + M[6] * V[1] + M[10] * V[2] + M[14] * W);
	}
}

TSharedPtr<FAshlarGltfModel> AshlarGltf::Parse(const TArray<uint8>& Bytes, FString* OutError)
{
	auto Fail = [OutError](const FString& Message) -> TSharedPtr<FAshlarGltfModel>
	{
		if (OutError)
		{
			*OutError = Message;
		}
		return nullptr;
	};

	cgltf_options Options = {};
	FDataGuard Guard;
	cgltf_result Result = cgltf_parse(&Options, Bytes.GetData(), static_cast<cgltf_size>(Bytes.Num()), &Guard.Data);
	if (Result != cgltf_result_success)
	{
		return Fail(FString::Printf(TEXT("Could not read the model: %s"), ResultText(Result)));
	}
	Result = cgltf_load_buffers(&Options, Guard.Data, "");
	if (Result != cgltf_result_success)
	{
		return Fail(FString::Printf(TEXT("Could not load the model's buffers: %s"), ResultText(Result)));
	}
	Result = cgltf_validate(Guard.Data);
	if (Result != cgltf_result_success)
	{
		return Fail(FString::Printf(TEXT("The model is not valid glTF: %s"), ResultText(Result)));
	}
	const cgltf_data& Data = *Guard.Data;

	const TSharedRef<FAshlarGltfModel> Model = MakeShared<FAshlarGltfModel>();
	if (Data.asset.generator)
	{
		Model->Generator = UTF8_TO_TCHAR(Data.asset.generator);
	}

	// Images: decoded once, shared by materials.
	for (cgltf_size Index = 0; Index < Data.images_count; ++Index)
	{
		const cgltf_image& Image = Data.images[Index];
		FAshlarGltfImage& Out = Model->Images.AddDefaulted_GetRef();
		Out.Name = Image.name ? UTF8_TO_TCHAR(Image.name) : FString::Printf(TEXT("image%d"), static_cast<int32>(Index));
		if (Image.buffer_view)
		{
			const uint8* Pixels = cgltf_buffer_view_data(Image.buffer_view);
			if (!Pixels || !DecodeImage(Pixels, static_cast<int64>(Image.buffer_view->size), Out))
			{
				Out.Pixels.Reset();
				Out.Width = Out.Height = 0;
			}
		}
	}

	for (cgltf_size Index = 0; Index < Data.materials_count; ++Index)
	{
		const cgltf_material& Material = Data.materials[Index];
		FAshlarGltfMaterial& Out = Model->Materials.AddDefaulted_GetRef();
		Out.Name = Material.name ? UTF8_TO_TCHAR(Material.name) : FString();
		Out.bDoubleSided = Material.double_sided != 0;
		if (Material.has_pbr_metallic_roughness)
		{
			const cgltf_pbr_metallic_roughness& Pbr = Material.pbr_metallic_roughness;
			Out.BaseColor = FLinearColor(Pbr.base_color_factor[0], Pbr.base_color_factor[1], Pbr.base_color_factor[2], Pbr.base_color_factor[3]);
			Out.Metallic = Pbr.metallic_factor;
			Out.Roughness = Pbr.roughness_factor;
			if (Pbr.base_color_texture.texture && Pbr.base_color_texture.texture->image)
			{
				const int32 ImageIndex = static_cast<int32>(Pbr.base_color_texture.texture->image - Data.images);
				if (Model->Images.IsValidIndex(ImageIndex) && Model->Images[ImageIndex].Pixels.Num() > 0)
				{
					Out.BaseColorImage = ImageIndex;
				}
			}
		}
		const float Strength = Material.has_emissive_strength ? Material.emissive_strength.emissive_strength : 1.f;
		Out.Emissive = FLinearColor(Material.emissive_factor[0], Material.emissive_factor[1], Material.emissive_factor[2]) * Strength;
	}

	// Every node with a mesh, in world space.
	for (cgltf_size NodeIndex = 0; NodeIndex < Data.nodes_count; ++NodeIndex)
	{
		const cgltf_node& Node = Data.nodes[NodeIndex];
		if (!Node.mesh)
		{
			continue;
		}
		float World[16];
		cgltf_node_transform_world(&Node, World);

		for (cgltf_size PrimitiveIndex = 0; PrimitiveIndex < Node.mesh->primitives_count; ++PrimitiveIndex)
		{
			const cgltf_primitive& Primitive = Node.mesh->primitives[PrimitiveIndex];
			if (Primitive.type != cgltf_primitive_type_triangles)
			{
				continue;
			}
			const cgltf_accessor* Position = nullptr;
			const cgltf_accessor* Normal = nullptr;
			const cgltf_accessor* Uv = nullptr;
			const cgltf_accessor* Color = nullptr;
			for (cgltf_size Attr = 0; Attr < Primitive.attributes_count; ++Attr)
			{
				const cgltf_attribute& Attribute = Primitive.attributes[Attr];
				switch (Attribute.type)
				{
				case cgltf_attribute_type_position: Position = Attribute.data; break;
				case cgltf_attribute_type_normal: Normal = Attribute.data; break;
				case cgltf_attribute_type_texcoord: if (Attribute.index == 0) Uv = Attribute.data; break;
				case cgltf_attribute_type_color: if (Attribute.index == 0) Color = Attribute.data; break;
				default: break;
				}
			}
			if (!Position || Position->count == 0)
			{
				continue;
			}

			FAshlarGltfSection& Section = Model->Sections.AddDefaulted_GetRef();
			Section.Material = Primitive.material ? static_cast<int32>(Primitive.material - Data.materials) : INDEX_NONE;
			const int32 Count = static_cast<int32>(Position->count);
			Section.Positions.Reserve(Count);
			for (int32 V = 0; V < Count; ++V)
			{
				float P[3] = {};
				cgltf_accessor_read_float(Position, V, P, 3);
				const FVector3f W = Transform(World, P, true);
				const FVector Unreal = AshlarGltf::ToUnreal(W.X, W.Y, W.Z);
				Section.Positions.Add(Unreal);
				Model->Bounds += Unreal;
			}
			if (Normal && Normal->count == Position->count)
			{
				Section.Normals.Reserve(Count);
				for (int32 V = 0; V < Count; ++V)
				{
					float N[3] = {};
					cgltf_accessor_read_float(Normal, V, N, 3);
					const FVector3f W = Transform(World, N, false);
					Section.Normals.Add(AshlarGltf::ToUnrealDirection(W.X, W.Y, W.Z).GetSafeNormal());
				}
			}
			if (Uv && Uv->count == Position->count)
			{
				Section.UV0.Reserve(Count);
				for (int32 V = 0; V < Count; ++V)
				{
					float T[2] = {};
					cgltf_accessor_read_float(Uv, V, T, 2);
					Section.UV0.Add(FVector2D(T[0], T[1]));
				}
			}
			if (Color && Color->count == Position->count)
			{
				Section.Colors.Reserve(Count);
				const cgltf_size Components = cgltf_num_components(Color->type);
				for (int32 V = 0; V < Count; ++V)
				{
					float C[4] = { 1.f, 1.f, 1.f, 1.f };
					cgltf_accessor_read_float(Color, V, C, Components);
					Section.Colors.Add(FLinearColor(C[0], C[1], C[2], C[3]).ToFColor(true));
				}
			}

			if (Primitive.indices)
			{
				Section.Indices.Reserve(static_cast<int32>(Primitive.indices->count));
				for (cgltf_size I = 0; I < Primitive.indices->count; ++I)
				{
					Section.Indices.Add(static_cast<int32>(cgltf_accessor_read_index(Primitive.indices, I)));
				}
			}
			else
			{
				for (int32 I = 0; I < Count; ++I)
				{
					Section.Indices.Add(I);
				}
			}
			Section.Indices.SetNum(Section.Indices.Num() - Section.Indices.Num() % 3);
			for (const int32 IndexValue : Section.Indices)
			{
				if (IndexValue < 0 || IndexValue >= Count)
				{
					return Fail(TEXT("The model has an index outside its vertices."));
				}
			}

			// Flat-ish normals when the file has none: face normals summed per vertex (glTF winding is counter-clockwise).
			if (Section.Normals.Num() != Count)
			{
				TArray<FVector> Sum;
				Sum.Init(FVector::ZeroVector, Count);
				for (int32 T = 0; T + 2 < Section.Indices.Num(); T += 3)
				{
					const int32 A = Section.Indices[T], B = Section.Indices[T + 1], C = Section.Indices[T + 2];
					// The axis swap mirrors space, so the cross product is taken in reverse.
					const FVector Face = FVector::CrossProduct(Section.Positions[C] - Section.Positions[A], Section.Positions[B] - Section.Positions[A]);
					Sum[A] += Face;
					Sum[B] += Face;
					Sum[C] += Face;
				}
				Section.Normals.Reset(Count);
				for (const FVector& N : Sum)
				{
					Section.Normals.Add(N.GetSafeNormal(UE_SMALL_NUMBER, FVector::UpVector));
				}
			}

			Model->VertexCount += Count;
			Model->TriangleCount += Section.Indices.Num() / 3;
		}
	}

	if (Model->Sections.Num() == 0)
	{
		return Fail(TEXT("The model has no triangle meshes."));
	}
	return Model;
}
