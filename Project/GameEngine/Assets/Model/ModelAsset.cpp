#include "GameEngine/pch.h"
#include "GameEngine/Assets/Model/ModelAsset.h"
#include "GameEngine/Graphics/Device/ResourceHelper.h"
#include "GameEngine/Graphics/Device/GraphicsDevice.h"
#include "GameEngine/Utility/Logger.h"
#include <cassert>
#include <algorithm>
#include <cstring>
#include <limits>
#include <string_view>
#include <stdexcept>
#include "GameEngine/Math/MathUtils.h"

namespace GameEngine {
namespace {
constexpr size_t kConstantBufferAlignment = D3D12_CONSTANT_BUFFER_DATA_PLACEMENT_ALIGNMENT;

Collider::AABB CalculateModelBounds(const std::vector<MeshData>& meshes) {
   const float limit = std::numeric_limits<float>::max();
   Collider::AABB bounds{{limit, limit, limit}, {-limit, -limit, -limit}};

   for (const auto& mesh : meshes) {
      for (const auto& vertex : mesh.vertices) {
         const auto& p = vertex.position;
         bounds.min = {std::min(bounds.min.x, p.x), std::min(bounds.min.y, p.y), std::min(bounds.min.z, p.z)};
         bounds.max = {std::max(bounds.max.x, p.x), std::max(bounds.max.y, p.y), std::max(bounds.max.z, p.z)};
      }
   }

   return bounds.min.x <= bounds.max.x ? bounds : Collider::AABB{};
}

size_t AlignConstantBufferSize(size_t size) {
   // D3D12のCBVは配置サイズを256バイト境界に揃える必要がある。
   // alignmentが2の累乗であることを利用し、除算なしで切り上げる。
   return (size + kConstantBufferAlignment - 1) & ~(kConstantBufferAlignment - 1);
}

Microsoft::WRL::ComPtr<ID3D12Resource> CreateUavBufferResource(ID3D12Device* device, size_t sizeInBytes) {
   // Compute Shaderが書き込むスキニング結果なので、CPU可視のUPLOADヒープではなく
   // GPUアクセスに適したDEFAULTヒープへUAV対応バッファを確保する。
   D3D12_HEAP_PROPERTIES heapProperties{};
   heapProperties.Type = D3D12_HEAP_TYPE_DEFAULT;

   D3D12_RESOURCE_DESC resourceDesc{};
   resourceDesc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
   resourceDesc.Width = sizeInBytes;
   resourceDesc.Height = 1;
   resourceDesc.DepthOrArraySize = 1;
   resourceDesc.MipLevels = 1;
   resourceDesc.SampleDesc.Count = 1;
   resourceDesc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
   resourceDesc.Flags = D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;

   Microsoft::WRL::ComPtr<ID3D12Resource> resource;
   HRESULT hr = device->CreateCommittedResource(&heapProperties, D3D12_HEAP_FLAG_NONE, &resourceDesc,
      D3D12_RESOURCE_STATE_COMMON, nullptr, IID_PPV_ARGS(resource.GetAddressOf()));
   assert(SUCCEEDED(hr));
   return resource;
}

std::pair<D3D12_CPU_DESCRIPTOR_HANDLE, D3D12_GPU_DESCRIPTOR_HANDLE> AllocateSrvUavDescriptor(
   GraphicsDevice* device, std::shared_ptr<SrvDescriptorAllocation>& allocation) {
   // 同じヒープ位置のCPU/GPUハンドルを対で返す。CPU側はView作成、GPU側は描画時の
   // ルートディスクリプタテーブル設定に使うため、indexを別々に進めてはならない。
   auto descriptor = device->AllocateSrvDescriptor();
   const UINT index = descriptor->GetIndex();
   std::pair<D3D12_CPU_DESCRIPTOR_HANDLE, D3D12_GPU_DESCRIPTOR_HANDLE> handle;
   handle.first = CD3DX12_CPU_DESCRIPTOR_HANDLE(
      device->GetSrvHeap()->GetCPUDescriptorHandleForHeapStart(), index, device->GetCbvSrvUavDescriptorSize());
   handle.second = CD3DX12_GPU_DESCRIPTOR_HANDLE(
      device->GetSrvHeap()->GetGPUDescriptorHandleForHeapStart(), index, device->GetCbvSrvUavDescriptorSize());
   allocation = std::move(descriptor);
   return handle;
}

void CreateStructuredBufferSrv(
   ID3D12Device* device, ID3D12Resource* resource, UINT elementCount, UINT stride, D3D12_CPU_DESCRIPTOR_HANDLE handle) {
   // 構造化バッファでは要素型をDXGI_FORMATではなくstrideでシェーダーへ伝える。
   D3D12_SHADER_RESOURCE_VIEW_DESC srvDesc{};
   srvDesc.Format = DXGI_FORMAT_UNKNOWN;
   srvDesc.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
   srvDesc.ViewDimension = D3D12_SRV_DIMENSION_BUFFER;
   srvDesc.Buffer.FirstElement = 0;
   srvDesc.Buffer.Flags = D3D12_BUFFER_SRV_FLAG_NONE;
   srvDesc.Buffer.NumElements = elementCount;
   srvDesc.Buffer.StructureByteStride = stride;
   device->CreateShaderResourceView(resource, &srvDesc, handle);
}

void CreateStructuredBufferUav(
   ID3D12Device* device, ID3D12Resource* resource, UINT elementCount, UINT stride, D3D12_CPU_DESCRIPTOR_HANDLE handle) {
   D3D12_UNORDERED_ACCESS_VIEW_DESC uavDesc{};
   uavDesc.Format = DXGI_FORMAT_UNKNOWN;
   uavDesc.ViewDimension = D3D12_UAV_DIMENSION_BUFFER;
   uavDesc.Buffer.FirstElement = 0;
   uavDesc.Buffer.NumElements = elementCount;
   uavDesc.Buffer.StructureByteStride = stride;
   device->CreateUnorderedAccessView(resource, nullptr, &uavDesc, handle);
}

}

void SkinCluster::CreateInputSkinningResourceViews(GraphicsDevice* device, SkinCluster& skinCluster,
   const std::vector<MeshData>& meshes, const std::vector<Microsoft::WRL::ComPtr<ID3D12Resource>>& vertexResources) {
   ID3D12Device* d3dDevice = device->GetDevice();

   // メッシュ番号を各リソース配列の共通キーとして使うため、空メッシュも含めて
   // 元のメッシュ数と同じ長さを確保し、作成できない要素だけ空ハンドルのまま残す。
   skinCluster.inputVertexDescriptors_.assign(meshes.size(), nullptr);
   skinCluster.influenceDescriptors_.assign(meshes.size(), nullptr);
   skinCluster.inputVertexSrvHandles_.clear();
   skinCluster.inputVertexSrvHandles_.resize(meshes.size());
   skinCluster.influenceSrvHandles_.clear();
   skinCluster.influenceSrvHandles_.resize(meshes.size());

   for (size_t meshIndex = 0; meshIndex < meshes.size(); ++meshIndex) {
      const auto& mesh = meshes[meshIndex];

      if (mesh.vertices.empty() || meshIndex >= vertexResources.size() ||
          meshIndex >= skinCluster.influenceResources_.size() || !vertexResources[meshIndex] ||
          !skinCluster.influenceResources_[meshIndex]) {
         continue;
      }

      // Compute Skinningは元頂点とウェイトを独立したStructuredBufferとして読む。
      skinCluster.inputVertexSrvHandles_[meshIndex] =
         AllocateSrvUavDescriptor(device, skinCluster.inputVertexDescriptors_[meshIndex]);
      CreateStructuredBufferSrv(d3dDevice, vertexResources[meshIndex].Get(), static_cast<UINT>(mesh.vertices.size()),
         sizeof(Mesh::VertexData), skinCluster.inputVertexSrvHandles_[meshIndex].first);

      skinCluster.influenceSrvHandles_[meshIndex] =
         AllocateSrvUavDescriptor(device, skinCluster.influenceDescriptors_[meshIndex]);
      CreateStructuredBufferSrv(d3dDevice, skinCluster.influenceResources_[meshIndex].Get(),
         static_cast<UINT>(mesh.vertices.size()), sizeof(VertexInfluence),
         skinCluster.influenceSrvHandles_[meshIndex].first);
   }
}

void SkinCluster::CreateOutputSkinningResources(
   GraphicsDevice* device, SkinCluster& skinCluster, const std::vector<MeshData>& meshes) {
   ID3D12Device* d3dDevice = device->GetDevice();

   // 出力頂点、VBV、UAV、定数バッファ、状態追跡を同じmeshIndexで参照できるよう、
   // 関連配列を一度すべて再構築する。インスタンスごとに出力先を共有しない設計である。
   skinCluster.skinnedVertexDescriptors_.assign(meshes.size(), nullptr);
   skinCluster.skinnedVertexResources_.clear();
   skinCluster.skinnedVertexResources_.resize(meshes.size());
   skinCluster.skinnedVertexBufferViews_.clear();
   skinCluster.skinnedVertexBufferViews_.resize(meshes.size());
   skinCluster.skinnedVertexUavHandles_.clear();
   skinCluster.skinnedVertexUavHandles_.resize(meshes.size());
   skinCluster.skinningConstantBuffers_.clear();
   skinCluster.skinningConstantBuffers_.resize(meshes.size());
   skinCluster.mappedSkinningConstants_.clear();
   skinCluster.mappedSkinningConstants_.resize(meshes.size(), nullptr);
   skinCluster.skinnedVertexResourceStates_.clear();
   skinCluster.skinnedVertexResourceStates_.resize(meshes.size(), D3D12_RESOURCE_STATE_COMMON);

   for (size_t meshIndex = 0; meshIndex < meshes.size(); ++meshIndex) {
      const auto& mesh = meshes[meshIndex];

      if (mesh.vertices.empty()) {
         continue;
      }

      // 一つのバッファをCompute ShaderではUAV、描画パイプラインではVBVとして使い回す。
      // 実行時にはskinnedVertexResourceStates_を基に適切なResourceBarrierを発行する。
      const size_t vertexBufferSize = sizeof(Mesh::VertexData) * mesh.vertices.size();
      skinCluster.skinnedVertexResources_[meshIndex] = CreateUavBufferResource(d3dDevice, vertexBufferSize);

      skinCluster.skinnedVertexBufferViews_[meshIndex].BufferLocation =
         skinCluster.skinnedVertexResources_[meshIndex]->GetGPUVirtualAddress();
      skinCluster.skinnedVertexBufferViews_[meshIndex].SizeInBytes = static_cast<UINT>(vertexBufferSize);
      skinCluster.skinnedVertexBufferViews_[meshIndex].StrideInBytes = sizeof(Mesh::VertexData);

      skinCluster.skinnedVertexUavHandles_[meshIndex] =
         AllocateSrvUavDescriptor(device, skinCluster.skinnedVertexDescriptors_[meshIndex]);
      CreateStructuredBufferUav(d3dDevice, skinCluster.skinnedVertexResources_[meshIndex].Get(),
         static_cast<UINT>(mesh.vertices.size()), sizeof(Mesh::VertexData),
         skinCluster.skinnedVertexUavHandles_[meshIndex].first);

      // 頂点数はDispatch側の範囲外アクセス防止に使う。CBV要件に合わせて確保サイズを整列する。
      skinCluster.skinningConstantBuffers_[meshIndex] =
         ResourceHelper::CreateBufferResource(d3dDevice, AlignConstantBufferSize(sizeof(GpuSkinningConstants)));
      skinCluster.skinningConstantBuffers_[meshIndex]->Map(
         0, nullptr, reinterpret_cast<void**>(&skinCluster.mappedSkinningConstants_[meshIndex]));

      if (skinCluster.mappedSkinningConstants_[meshIndex]) {
         skinCluster.mappedSkinningConstants_[meshIndex]->numVertices =
            static_cast<uint32_t>(mesh.vertices.size());
      }
   }
}

bool ModelAsset::LoadFile(GraphicsDevice* device, const std::string& modelPath, const std::string& modelName) {
   auto modelData = LoadModelFile(modelPath, modelName);

   if (modelData.meshes.empty()) {
      return false;
   }

   if (!device || !device->GetDevice()) {
      Logger::Error("Model load requires a graphics device: " + modelPath + "/" + modelName);
      return false;
   }

   graphicsDevice_ = device;
   ID3D12Device* d3dDevice = device->GetDevice();

   // 再ロード時に旧モデルの骨情報やGPUリソースを引き継がないよう、CPUデータから作り直す。
   modelData_ = std::move(modelData);
   localBounds_ = CalculateModelBounds(modelData_.meshes);
   hasSkinningData_ = !modelData_.skinClusterData.empty();
   skeleton_ = CreateSkeleton(modelData_.rootNode, modelData_);
   skinCluster_.reset();

   // Assimpのメッシュ境界を保ったままGPUリソースを一対一で作る。
   // materialIndexやスキニングウェイトもmeshIndexを共有するため、結合は行わない。
   vertexResources_.resize(modelData_.meshes.size());
   vertexBufferViews_.resize(modelData_.meshes.size());
   mappedVertexData_.resize(modelData_.meshes.size());
   indexResources_.resize(modelData_.meshes.size());
   indexBufferViews_.resize(modelData_.meshes.size());
   mappedIndexData_.resize(modelData_.meshes.size());

   for (size_t i = 0; i < modelData_.meshes.size(); ++i) {
      const auto& mesh = modelData_.meshes[i];

      // 静的な入力頂点/インデックスは永続MapしたUPLOADリソースへ転送する。
      // 描画中もCPUポインターを保持し、アセット寿命中に再生成しない前提である。
      vertexResources_[i] =
         ResourceHelper::CreateBufferResource(d3dDevice, sizeof(Mesh::VertexData) * mesh.vertices.size());

      vertexBufferViews_[i].BufferLocation = vertexResources_[i]->GetGPUVirtualAddress();
      vertexBufferViews_[i].SizeInBytes = static_cast<UINT>(sizeof(Mesh::VertexData) * mesh.vertices.size());
      vertexBufferViews_[i].StrideInBytes = sizeof(Mesh::VertexData);

      vertexResources_[i]->Map(0, nullptr, reinterpret_cast<void**>(&mappedVertexData_[i]));
      std::memcpy(mappedVertexData_[i], mesh.vertices.data(), sizeof(Mesh::VertexData) * mesh.vertices.size());

      indexResources_[i] = ResourceHelper::CreateBufferResource(d3dDevice, sizeof(uint32_t) * mesh.indices.size());
      indexBufferViews_[i].BufferLocation = indexResources_[i]->GetGPUVirtualAddress();
      indexBufferViews_[i].Format = DXGI_FORMAT_R32_UINT;
      indexBufferViews_[i].SizeInBytes = static_cast<UINT>(sizeof(uint32_t) * mesh.indices.size());

      indexResources_[i]->Map(0, nullptr, reinterpret_cast<void**>(&mappedIndexData_[i]));
      std::memcpy(mappedIndexData_[i], mesh.indices.data(), sizeof(uint32_t) * mesh.indices.size());
   }

   // ボーンを持たないモデルではスキニング用ディスクリプタを消費しない。
   if (hasSkinningData_ && skeleton_ && !skeleton_->GetJoints().empty() && !modelData_.meshes.empty()) {
      skinCluster_ = SkinCluster::Create(device, *skeleton_, modelData_, vertexResources_);
   }

   return true;
}

std::optional<SkinCluster> ModelAsset::CreateSkinClusterInstance() const {
   if (!hasSkinningData_ || !graphicsDevice_ || !skeleton_ || !skinCluster_) {
      return std::nullopt;
   }

   return skinCluster_->CreateInstance(graphicsDevice_, *skeleton_, modelData_.meshes);
}

std::optional<SkinCluster> SkinCluster::CreateInstance(
   GraphicsDevice* device, const Skeleton& skeleton, const std::vector<MeshData>& meshes) const try {
   if (!device || !device->GetDevice() || !HasPalette() ||
       skeleton.GetJoints().size() != inverseBindPoseMatrices_.size()) {
      return std::nullopt;
   }

   // テンプレートから不変な入力頂点・Influenceを共有しつつ、アニメーション姿勢で毎フレーム
   // 変化するPaletteとスキニング出力だけをインスタンス専用に差し替える。
   SkinCluster instance;

   // 読み取り専用の入力だけを共有し、出力リソースと遷移状態の別名を作らない。
   instance.inverseBindPoseMatrices_ = inverseBindPoseMatrices_;
   instance.influenceResources_ = influenceResources_;
   instance.influenceBufferViews_ = influenceBufferViews_;
   instance.mappedInfluenceData_ = mappedInfluenceData_;
   instance.inputVertexSrvHandles_ = inputVertexSrvHandles_;
   instance.influenceSrvHandles_ = influenceSrvHandles_;
   instance.inputVertexDescriptors_ = inputVertexDescriptors_;
   instance.influenceDescriptors_ = influenceDescriptors_;
   ID3D12Device* d3dDevice = device->GetDevice();

   instance.paletteResource_ =
      ResourceHelper::CreateBufferResource(d3dDevice, sizeof(GpuSkinningPaletteEntry) * skeleton.GetJoints().size());
   GpuSkinningPaletteEntry* paletteData = nullptr;
   instance.paletteResource_->Map(0, nullptr, reinterpret_cast<void**>(&paletteData));
   instance.mappedPalette_ = {paletteData, skeleton.GetJoints().size()};

   instance.paletteSrvHandle_ = AllocateSrvUavDescriptor(device, instance.paletteDescriptor_);

   D3D12_SHADER_RESOURCE_VIEW_DESC paletteSrvDesc{};
   paletteSrvDesc.Format = DXGI_FORMAT_UNKNOWN;
   paletteSrvDesc.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
   paletteSrvDesc.ViewDimension = D3D12_SRV_DIMENSION_BUFFER;
   paletteSrvDesc.Buffer.FirstElement = 0;
   paletteSrvDesc.Buffer.Flags = D3D12_BUFFER_SRV_FLAG_NONE;
   paletteSrvDesc.Buffer.NumElements = static_cast<UINT>(skeleton.GetJoints().size());
   paletteSrvDesc.Buffer.StructureByteStride = sizeof(GpuSkinningPaletteEntry);
   d3dDevice->CreateShaderResourceView(
      instance.paletteResource_.Get(), &paletteSrvDesc, instance.paletteSrvHandle_.first);

   // アニメーション適用前でもBind Poseで正しく描ける初期Paletteを設定する。
   for (size_t jointIndex = 0; jointIndex < skeleton.GetJoints().size(); ++jointIndex) {
      const Matrix4x4 skinMatrix =
         instance.inverseBindPoseMatrices_[jointIndex] * skeleton.GetJoints()[jointIndex].skeletonSpaceMatrix;
      instance.mappedPalette_[jointIndex].skeletonSpaceMatrix = skinMatrix;
      instance.mappedPalette_[jointIndex].skeletonSpaceInverseTransposeMatrix = skinMatrix.Inverse().Transpose();
   }

   CreateOutputSkinningResources(device, instance, meshes);

   return instance;
} catch (const std::overflow_error& error) {

   Logger::EngineWarning("Could not create skin cluster instance: " + std::string(error.what()));
   return std::nullopt;
}

ModelData ModelAsset::LoadModelFile(const std::string& directoryPath, const std::string& filename) {
   ModelData modelData;

   Assimp::Importer importer;
   std::string filePath = directoryPath + "/" + filename;

   // エンジンの座標系へ合わせるため、Assimp側で面の向きとUVの上下を反転し、
   // 後段が三角形だけを前提にできるよう全ポリゴンを三角形化する。
   const aiScene* scene =
      importer.ReadFile(filePath.c_str(), aiProcess_FlipWindingOrder | aiProcess_FlipUVs | aiProcess_GenSmoothNormals |
                                             aiProcess_Triangulate | aiProcess_ValidateDataStructure);

   // 壊れたデータはGPU確保やアセット登録より前に失敗として返す。
   if (!scene) {
      Logger::Error("Model import failed: " + filePath + " (" + importer.GetErrorString() + ")");
      return modelData;
   }

   if (!scene->HasMeshes() || !scene->mRootNode) {
      Logger::Error("Model import produced no meshes or root node: " + filePath);
      return modelData;
   }

   for (uint32_t meshIndex = 0; meshIndex < scene->mNumMeshes; ++meshIndex) {
      aiMesh* mesh = scene->mMeshes[meshIndex];

      // 三角形描画とスキニングが前提とする配列を、デコード結果に対して確認する。
      if (!mesh || !mesh->HasPositions() || !mesh->HasNormals() || !mesh->HasFaces()) {
         Logger::Error("Model mesh requires vertices, normals and triangle faces: " + filePath);
         return {};
      }

      MeshData meshData;
      meshData.materialIndex = mesh->mMaterialIndex;

      meshData.vertices.reserve(mesh->mNumVertices);

      for (uint32_t vertexIndex = 0; vertexIndex < mesh->mNumVertices; ++vertexIndex) {
         aiVector3D& position = mesh->mVertices[vertexIndex];
         aiVector3D& normal = mesh->mNormals[vertexIndex];

         // Assimpの右手系からエンジンの左手系へ移すためX成分を反転する。
         // 法線にも同じ変換を適用し、ライティングと頂点位置の向きを一致させる。
         Mesh::VertexData vertex;
         vertex.position = Vector4(-position.x, position.y, position.z, 1.0f);
         vertex.normal = Vector3(-normal.x, normal.y, normal.z);

         if (mesh->HasTextureCoords(0)) {
            aiVector3D& texCoord = mesh->mTextureCoords[0][vertexIndex];
            vertex.texCoord = Vector2(texCoord.x, texCoord.y);
         } else {
            vertex.texCoord = Vector2(0.0f, 0.0f);
         }

         meshData.vertices.push_back(vertex);
      }

      meshData.indices.reserve(mesh->mNumFaces * 3);

      for (uint32_t faceIndex = 0; faceIndex < mesh->mNumFaces; ++faceIndex) {
         aiFace& face = mesh->mFaces[faceIndex];

         if (face.mNumIndices != 3 || !face.mIndices) {
            Logger::Error("Model contains a non-triangle face: " + filePath);
            return {};
         }

         for (uint32_t element = 0; element < face.mNumIndices; ++element) {
            if (face.mIndices[element] >= mesh->mNumVertices) {
               Logger::Error("Model contains an invalid vertex index: " + filePath);
               return {};
            }

            meshData.indices.push_back(face.mIndices[element]);
         }
      }

      modelData.meshes.push_back(meshData);

      // ウェイトはメッシュをまたいで同名Jointへ集約し、各要素にmeshIndexを保持する。
      // これによりCreateSkinClusterで対応するInfluenceバッファへ振り分けられる。
      for (uint32_t boneIndex = 0; boneIndex < mesh->mNumBones; ++boneIndex) {
         aiBone* bone = mesh->mBones[boneIndex];

         if (!bone || (bone->mNumWeights && !bone->mWeights)) {
            Logger::Error("Model contains invalid bone data: " + filePath);
            return {};
         }

         std::string jointName = bone->mName.C_Str();
         JointWeightData& jointWeightData = modelData.skinClusterData[jointName];

         // Assimpのoffset matrixはいったんBind Poseへ戻して座標系変換し、
         // エンジン形式で再度逆行列化する。行列要素を直接反転するより変換規則が明確になる。
         aiMatrix4x4 bindPoseMatrixAssimp = bone->mOffsetMatrix.Inverse();
         aiVector3D scale, translation;
         aiQuaternion rotation;
         bindPoseMatrixAssimp.Decompose(scale, rotation, translation);
         Transform bindPoseTransform;
         bindPoseTransform.scale = Vector3(scale.x, scale.y, scale.z);
         bindPoseTransform.translation = Vector3(-translation.x, translation.y, translation.z);
         bindPoseTransform.SetRotationQuaternion(Quaternion(rotation.x, -rotation.y, -rotation.z, rotation.w));
         Matrix4x4 bindPoseMatrix = MakeAffineMatrix(bindPoseTransform);
         jointWeightData.inverseBindPoseMatrix = bindPoseMatrix.Inverse();

         for (uint32_t weightIndex = 0; weightIndex < bone->mNumWeights; ++weightIndex) {
            if (bone->mWeights[weightIndex].mVertexId >= mesh->mNumVertices) {
               Logger::Error("Model contains an invalid bone vertex index: " + filePath);
               return {};
            }

            jointWeightData.vertexWeights.push_back(
               {bone->mWeights[weightIndex].mWeight, bone->mWeights[weightIndex].mVertexId, meshIndex});
         }
      }
   }

   for (uint32_t materialIndex = 0; materialIndex < scene->mNumMaterials; ++materialIndex) {
      MaterialAsset materialAsset{};
      aiMaterial* material = scene->mMaterials[materialIndex];

      if (material->GetTextureCount(aiTextureType_DIFFUSE) != 0) {
         aiString textureFilePath;
         material->GetTexture(aiTextureType_DIFFUSE, 0, &textureFilePath);
         materialAsset.textureFilePath = directoryPath + "/" + textureFilePath.C_Str();
      }

      modelData.materials.push_back(materialAsset);
   }

   modelData.rootNode = ReadNode(scene->mRootNode);
   return modelData;
}

Node ModelAsset::ReadNode(aiNode* node) {
   Node result;
   aiMatrix4x4 aiLocalMatrix = node->mTransformation;
   aiLocalMatrix.Transpose();

   // ノードも頂点と同じ座標系へ変換する。階層のローカルTransformを変換してから
   // 再合成することで、親子連結後のSkeleton空間をエンジン側の規約に統一する。
   aiVector3D scale, translation;
   aiQuaternion rotation;
   node->mTransformation.Decompose(scale, rotation, translation);
   result.transform.scale = Vector3(scale.x, scale.y, scale.z);
   result.transform.translation = Vector3(-translation.x, translation.y, translation.z);
   result.transform.SetRotationQuaternion(Quaternion(rotation.x, -rotation.y, -rotation.z, rotation.w));
   result.localMatrix = MakeAffineMatrix(result.transform);

   result.name = node->mName.C_Str();

   // Assimpの木構造と順序を保ち、後段で親Indexを安定して割り当てられるよう再帰コピーする。
   result.children.resize(node->mNumChildren);

   for (uint32_t childIndex = 0; childIndex < node->mNumChildren; ++childIndex) {
      result.children[childIndex] = ReadNode(node->mChildren[childIndex]);
   }

   return result;
}

Skeleton ModelAsset::CreateSkeleton(const Node& rootNode, const ModelData& modelData) {
   (void)modelData;
   Skeleton skeleton;

   // まず深さ優先で連続配列へ平坦化し、次に名前検索用MapとSkeleton空間行列を構築する。
   std::vector<Joint> joints;
   const int32_t root = CreateJoint(rootNode, {}, joints);

   if (!skeleton.BuildHierarchy(std::move(joints), root)) {
      Logger::Warning("[ModelAsset] Invalid skeleton hierarchy.");
   }

   return skeleton;
}

int32_t ModelAsset::CreateJoint(const Node& node, const std::optional<int32_t>& parent, std::vector<Joint>& joints) {
   Joint joint;
   joint.name = node.name;
   joint.localMatrix = node.localMatrix;
   joint.skeletonSpaceMatrix = MakeIdentity4x4();
   joint.transform = node.transform;

   // push_back前の末尾番号をJointの安定Indexとし、子はこのIndexだけを親参照として保持する。
   joint.index = static_cast<int32_t>(joints.size());
   joint.parent = parent;
   joints.push_back(joint);

   for (const Node& child : node.children) {
      int32_t childIndex = CreateJoint(child, joint.index, joints);
      joints[joint.index].children.push_back(childIndex);
   }

   return joint.index;
}

SkinCluster SkinCluster::Create(GraphicsDevice* device, const Skeleton& skeleton, const ModelData& modelData,
   const std::vector<Microsoft::WRL::ComPtr<ID3D12Resource>>& vertexResources) {
   SkinCluster skinCluster;

   if (!device || !device->GetDevice() || skeleton.GetJoints().empty()) {
      return skinCluster;
   }

   ID3D12Device* d3dDevice = device->GetDevice();

   if (modelData.meshes.empty()) {
      return skinCluster;
   }

   // 1) palette用Resourceを確保
   skinCluster.paletteResource_ =
      ResourceHelper::CreateBufferResource(d3dDevice, sizeof(GpuSkinningPaletteEntry) * skeleton.GetJoints().size());
   GpuSkinningPaletteEntry* paletteData = nullptr;
   skinCluster.paletteResource_->Map(0, nullptr, reinterpret_cast<void**>(&paletteData));
   skinCluster.mappedPalette_ = {paletteData, skeleton.GetJoints().size()};

   // 2) palette用SRVを作成
   {
      skinCluster.paletteSrvHandle_ = AllocateSrvUavDescriptor(device, skinCluster.paletteDescriptor_);

      D3D12_SHADER_RESOURCE_VIEW_DESC paletteSrvDesc{};
      paletteSrvDesc.Format = DXGI_FORMAT_UNKNOWN;
      paletteSrvDesc.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
      paletteSrvDesc.ViewDimension = D3D12_SRV_DIMENSION_BUFFER;
      paletteSrvDesc.Buffer.FirstElement = 0;
      paletteSrvDesc.Buffer.Flags = D3D12_BUFFER_SRV_FLAG_NONE;
      paletteSrvDesc.Buffer.NumElements = static_cast<UINT>(skeleton.GetJoints().size());
      paletteSrvDesc.Buffer.StructureByteStride = sizeof(GpuSkinningPaletteEntry);
      d3dDevice->CreateShaderResourceView(
         skinCluster.paletteResource_.Get(), &paletteSrvDesc, skinCluster.paletteSrvHandle_.first);
   }

   // 3) influence用Resourceを確保
   // メッシュごとに頂点番号が0から始まるため、Influenceもメッシュ単位で分離する。
   skinCluster.influenceResources_.resize(modelData.meshes.size());
   skinCluster.influenceBufferViews_.resize(modelData.meshes.size());
   skinCluster.mappedInfluenceData_.resize(modelData.meshes.size(), nullptr);

   // 4) influence用VBVを作成
   for (size_t meshIndex = 0; meshIndex < modelData.meshes.size(); ++meshIndex) {
      const auto& mesh = modelData.meshes[meshIndex];
      skinCluster.influenceResources_[meshIndex] =
         ResourceHelper::CreateBufferResource(d3dDevice, sizeof(VertexInfluence) * mesh.vertices.size());

      VertexInfluence* mappedInfluence = nullptr;
      skinCluster.influenceResources_[meshIndex]->Map(0, nullptr, reinterpret_cast<void**>(&mappedInfluence));
      skinCluster.mappedInfluenceData_[meshIndex] = mappedInfluence;

      // weightsの0は空きスロット判定に使い、jointIndicesの-1は未割り当てをシェーダーへ明示する。
      if (mappedInfluence && !mesh.vertices.empty()) {
         std::memset(mappedInfluence, 0, sizeof(VertexInfluence) * mesh.vertices.size());
      }

      for (size_t vertexIndex = 0; vertexIndex < mesh.vertices.size(); ++vertexIndex) {
         auto& influence = mappedInfluence[vertexIndex];
         influence.jointIndices.fill(-1);
      }

      skinCluster.influenceBufferViews_[meshIndex].BufferLocation =
         skinCluster.influenceResources_[meshIndex]->GetGPUVirtualAddress();
      skinCluster.influenceBufferViews_[meshIndex].SizeInBytes =
         static_cast<UINT>(sizeof(VertexInfluence) * mesh.vertices.size());
      skinCluster.influenceBufferViews_[meshIndex].StrideInBytes = sizeof(VertexInfluence);
   }

   CreateInputSkinningResourceViews(device, skinCluster, modelData.meshes, vertexResources);
   CreateOutputSkinningResources(device, skinCluster, modelData.meshes);

   // 5) InverseBindPoseMatrixの保存領域を作成
   skinCluster.inverseBindPoseMatrices_.resize(skeleton.GetJoints().size());
   std::generate(
      skinCluster.inverseBindPoseMatrices_.begin(), skinCluster.inverseBindPoseMatrices_.end(), MakeIdentity4x4);

   // 6) ModelDataのSkinCluster情報を解析してInfluenceの中身を埋める
   // Skeletonに存在しないBoneはインポート対象外ノードとして無視し、配列境界も個別に検証する。
   for (const auto& jointWeight : modelData.skinClusterData) {
      auto it = skeleton.GetJointMap().find(jointWeight.first);

      if (it == skeleton.GetJointMap().end()) {
         continue;
      }

      const int32_t jointIndex = it->second;

      if (jointIndex < 0 || static_cast<size_t>(jointIndex) >= skinCluster.inverseBindPoseMatrices_.size()) {
         continue;
      }

      skinCluster.inverseBindPoseMatrices_[static_cast<size_t>(jointIndex)] = jointWeight.second.inverseBindPoseMatrix;

      for (const auto& vertexWeight : jointWeight.second.vertexWeights) {
         if (vertexWeight.meshIndex >= modelData.meshes.size()) {
            continue;
         }

         const auto& mesh = modelData.meshes[vertexWeight.meshIndex];

         if (vertexWeight.vertexId >= mesh.vertices.size()) {
            continue;
         }

         VertexInfluence* mappedInfluence = skinCluster.mappedInfluenceData_[vertexWeight.meshIndex];

         if (!mappedInfluence) {
            continue;
         }

         auto& influence = mappedInfluence[vertexWeight.vertexId];

         // シェーダーが扱う最大Influence数まで先着順に格納する。上限を超えるウェイトは
         // 書き込まず、後段の正規化で採用分だけを合計1へ戻す。
         for (uint32_t index = 0; index < kNumMaxInfluence; ++index) {
            if (influence.weights[index] == 0.0f) {
               influence.weights[index] = vertexWeight.weight;
               influence.jointIndices[index] = jointIndex;
               break;
            }
         }
      }
   }

   // 上限超過の切り捨てや入力誤差があっても、頂点位置がウェイト総和で伸縮しないよう正規化する。
   for (size_t meshIndex = 0; meshIndex < modelData.meshes.size(); ++meshIndex) {
      const auto& mesh = modelData.meshes[meshIndex];
      VertexInfluence* mappedInfluence = skinCluster.mappedInfluenceData_[meshIndex];

      if (!mappedInfluence) {
         continue;
      }

      for (size_t vertexIndex = 0; vertexIndex < mesh.vertices.size(); ++vertexIndex) {
         auto& influence = mappedInfluence[vertexIndex];
         float totalWeight = 0.0f;

         for (float weight : influence.weights) {
            totalWeight += weight;
         }

         if (totalWeight > 0.0f) {
            const float invWeight = 1.0f / totalWeight;

            for (float& weight : influence.weights) {
               weight *= invWeight;
            }
         }
      }
   }

   // 法線には平行移動を除き非一様スケールにも対応できる逆転置行列を別途渡す。
   for (size_t jointIndex = 0; jointIndex < skeleton.GetJoints().size(); ++jointIndex) {
      const Matrix4x4 skinMatrix =
         skinCluster.inverseBindPoseMatrices_[jointIndex] * skeleton.GetJoints()[jointIndex].skeletonSpaceMatrix;
      skinCluster.mappedPalette_[jointIndex].skeletonSpaceMatrix = skinMatrix;
      skinCluster.mappedPalette_[jointIndex].skeletonSpaceInverseTransposeMatrix = skinMatrix.Inverse().Transpose();
   }

   return skinCluster;
}

bool SkinCluster::ApplyPose(const Skeleton& pose) {
   const auto& joints = pose.GetJoints();

   if (joints.size() != inverseBindPoseMatrices_.size() || joints.size() != mappedPalette_.size()) {
      return false;
   }

   for (size_t i = 0; i < joints.size(); ++i) {
      const Matrix4x4 skin = inverseBindPoseMatrices_[i] * joints[i].skeletonSpaceMatrix;
      mappedPalette_[i] = {skin, skin.Inverse().Transpose()};
   }

   return true;
}

bool SkinCluster::CanSkinVertices(size_t meshIndex, size_t count) const {
   return HasComputeSkinningResources(meshIndex) && count > 0 &&
          count <= static_cast<size_t>(D3D12_CS_DISPATCH_MAX_THREAD_GROUPS_PER_DIMENSION) * 1024 &&
          count == mappedSkinningConstants_[meshIndex]->numVertices &&
          count <= skinnedVertexBufferViews_[meshIndex].SizeInBytes / sizeof(Mesh::VertexData);
}

bool SkinCluster::DispatchSkinning(
   ID3D12GraphicsCommandList* commands, size_t index, const std::array<UINT, 5>& slots) {
   if (!commands || !HasComputeSkinningResources(index)) {
      return false;
   }

   const UINT count = mappedSkinningConstants_[index]->numVertices;

   if (!CanSkinVertices(index, count)) {
      return false;
   }

   // リソース状態と実際のBarrierを同じ所有側で記録し、描画パス間の重複管理を防ぐ。
   auto transition = [&](D3D12_RESOURCE_STATES after) {
      auto& before = skinnedVertexResourceStates_[index];

      if (before == after) return;

      D3D12_RESOURCE_BARRIER barrier{};
      barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
      barrier.Transition = {
         skinnedVertexResources_[index].Get(), D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES, before, after};
      commands->ResourceBarrier(1, &barrier);
      before = after;
   };
   transition(D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
   commands->SetComputeRootConstantBufferView(slots[0], skinningConstantBuffers_[index]->GetGPUVirtualAddress());
   commands->SetComputeRootDescriptorTable(slots[1], paletteSrvHandle_.second);
   commands->SetComputeRootDescriptorTable(slots[2], inputVertexSrvHandles_[index].second);
   commands->SetComputeRootDescriptorTable(slots[3], influenceSrvHandles_[index].second);
   commands->SetComputeRootDescriptorTable(slots[4], skinnedVertexUavHandles_[index].second);
   commands->Dispatch((count + 1023) / 1024, 1, 1);
   transition(D3D12_RESOURCE_STATE_VERTEX_AND_CONSTANT_BUFFER);
   return true;
}

Vector3 SkinCluster::EvaluateSkinnedPosition(
   size_t meshIndex, uint32_t vertexIndex, const Vector3& bindPosition) const {
   if (meshIndex >= mappedSkinningConstants_.size() || !mappedSkinningConstants_[meshIndex] ||
       vertexIndex >= mappedSkinningConstants_[meshIndex]->numVertices) {
      return bindPosition;
   }

   if (meshIndex >= mappedInfluenceData_.size() || !mappedInfluenceData_[meshIndex]) {
      return bindPosition;
   }

   const VertexInfluence& influence = mappedInfluenceData_[meshIndex][vertexIndex];
   Vector3 skinnedPosition(0.0f, 0.0f, 0.0f);
   float totalWeight = 0.0f;

   // GPUと同じ最大影響数だけを合成し、欠損・未正規化ウェイトは最後に補正する。
   for (uint32_t influenceIndex = 0; influenceIndex < kNumMaxInfluence; ++influenceIndex) {
      const float weight = influence.weights[influenceIndex];
      const int32_t jointIndex = influence.jointIndices[influenceIndex];

      if (weight <= 0.0f || jointIndex < 0 || static_cast<size_t>(jointIndex) >= mappedPalette_.size()) {
         continue;
      }

      skinnedPosition +=
         TransformCoordinate(
            bindPosition, mappedPalette_[static_cast<size_t>(jointIndex)].skeletonSpaceMatrix) * weight;
      totalWeight += weight;
   }

   return totalWeight > 0.0001f ? skinnedPosition / totalWeight : bindPosition;
}

bool SkinCluster::TryResolveJointMatrix(size_t index, Matrix4x4& matrix) const {
   if (index >= inverseBindPoseMatrices_.size() || index >= mappedPalette_.size()) {
      return false;
   }

   matrix = inverseBindPoseMatrices_[index].Inverse() * mappedPalette_[index].skeletonSpaceMatrix;
   return true;
}

}

namespace GameEngine {

bool SkinCluster::HasComputeSkinningResources(size_t meshIndex) const {
   return HasPalette() && meshIndex < skinnedVertexResourceStates_.size() &&
          meshIndex < mappedSkinningConstants_.size() && mappedSkinningConstants_[meshIndex] &&
          meshIndex < inputVertexSrvHandles_.size() && meshIndex < influenceSrvHandles_.size() &&
          meshIndex < skinnedVertexResources_.size() && meshIndex < skinnedVertexBufferViews_.size() &&
          meshIndex < skinnedVertexUavHandles_.size() && meshIndex < skinningConstantBuffers_.size() &&
          inputVertexSrvHandles_[meshIndex].second.ptr != 0 && influenceSrvHandles_[meshIndex].second.ptr != 0 &&
          skinnedVertexResources_[meshIndex] && skinnedVertexUavHandles_[meshIndex].second.ptr != 0 &&
          skinningConstantBuffers_[meshIndex];
}

const D3D12_VERTEX_BUFFER_VIEW* SkinCluster::GetSkinnedVertexBufferView(size_t meshIndex) const {
   if (meshIndex >= skinnedVertexBufferViews_.size()) {
      return nullptr;
   }

   return &skinnedVertexBufferViews_[meshIndex];
}

const D3D12_VERTEX_BUFFER_VIEW* SkinCluster::GetInfluenceBufferView(size_t meshIndex) const {
   if (meshIndex >= influenceBufferViews_.size()) {
      return nullptr;
   }

   return &influenceBufferViews_[meshIndex];
}

const D3D12_VERTEX_BUFFER_VIEW& ModelAsset::GetVertexBufferView(size_t index) const {
   assert(index < vertexBufferViews_.size());
   return vertexBufferViews_[index];
}

ID3D12Resource* ModelAsset::GetVertexBuffer(size_t index) const {
   assert(index < vertexResources_.size());
   return vertexResources_[index].Get();
}

const D3D12_INDEX_BUFFER_VIEW& ModelAsset::GetIndexBufferView(size_t index) const {
   assert(index < indexBufferViews_.size());
   return indexBufferViews_[index];
}

const std::vector<uint32_t>& ModelAsset::GetIndices(size_t index) const {
   assert(index < modelData_.meshes.size());
   return modelData_.meshes[index].indices;
}

const std::vector<Mesh::VertexData>& ModelAsset::GetVertices(size_t index) const {
   assert(index < modelData_.meshes.size());
   return modelData_.meshes[index].vertices;
}

const MaterialAsset& ModelAsset::GetMaterialAsset(size_t index) const {
   assert(index < modelData_.materials.size());
   return modelData_.materials[index];
}

} // namespace GameEngine
