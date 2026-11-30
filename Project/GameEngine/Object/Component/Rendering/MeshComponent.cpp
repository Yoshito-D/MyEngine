#include "GameEngine/pch.h"
#include "GameEngine/Scene/SceneWorld.h"
#include "GameEngine/Utility/Logger.h"
#include "GameEngine/Editor/ParameterAssetEditor.h"
#include <cstdint>
#include "GameEngine/Object/Component/Rendering/MeshComponent.h"
#include "GameEngine/Object/Component/Base/ComponentRegistry.h"
#include "GameEngine/Graphics/Resources/Mesh.h"
#include "GameEngine/Graphics/Resources/PrimitiveMeshFactory.h"
#include "GameEngine/Framework/EngineContext.h"
#include "GameEngine/Graphics/Resources/Texture.h"
#include "GameEngine/Object/Object.h"

#include <algorithm>
#include <string>

#ifdef USE_IMGUI
#include "imgui.h"
#include "GameEngine/Editor/EditorReferenceWidgets.h"
#include "GameEngine/Editor/ImGui/ImGuiHelper.h"
#endif

namespace {
const bool kRegistered = GameEngine::ComponentRegistry::GetInstance().RegisterFactory(
   GameEngine::MeshComponent::kTypeName,
   [](GameEngine::Object& o) -> GameEngine::IObjectComponent* { return o.AddComponent<GameEngine::MeshComponent>(); },
   GameEngine::MeshComponent::kDisplayName, GameEngine::ObjectType::Model | GameEngine::ObjectType::Sprite);

const char* ToSourceTypeName(GameEngine::MeshComponent::SourceType sourceType) {
   return sourceType == GameEngine::MeshComponent::SourceType::Primitive ? "Primitive" : "ModelFile";
}

GameEngine::MeshComponent::SourceType ParseSourceType(
   const nlohmann::json& value) {
   if (value.is_string()) {
      const std::string name = value.get<std::string>();

      if (name == "ModelFile") {
         return GameEngine::MeshComponent::SourceType::ModelFile;
      }

      if (name == "Primitive") {
         return GameEngine::MeshComponent::SourceType::Primitive;
      }
   }

   Logger::Fail("Invalid sourceType value: " + value.dump());
}

const char* ToPrimitiveTypeName(GameEngine::MeshComponent::PrimitiveType primitiveType) {
   const auto* definition = GameEngine::PrimitiveMeshFactory::Find(primitiveType);
   return definition ? definition->name : "Quad";
}

GameEngine::MeshComponent::PrimitiveType ParsePrimitiveType(
   const nlohmann::json& value) {
   if (value.is_string()) {
      if (const auto* definition = GameEngine::PrimitiveMeshFactory::Find(value.get<std::string>())) {
         return definition->type;
      }
   }

   Logger::Fail("Invalid primitiveType value: " + value.dump());
}

bool ReadVector2(const nlohmann::json& data, const char* key, GameEngine::Vector2& out) {
   if (!data.contains(key) || !data.at(key).is_array() || data.at(key).size() != 2) {
      return false;
   }

   out.x = data.at(key)[0].get<float>();
   out.y = data.at(key)[1].get<float>();
   return true;
}

bool ReadVector3(const nlohmann::json& data, const char* key, GameEngine::Vector3& out) {
   if (!data.contains(key) || !data.at(key).is_array() || data.at(key).size() != 3) {
      return false;
   }

   out.x = data.at(key)[0].get<float>();
   out.y = data.at(key)[1].get<float>();
   out.z = data.at(key)[2].get<float>();
   return true;
}

const char* ToPlaneOrientationName(GameEngine::MeshComponent::PlaneOrientation orientation) {
   switch (orientation) {
      case GameEngine::MeshComponent::PlaneOrientation::XZ:
         return "XZ";
      case GameEngine::MeshComponent::PlaneOrientation::YZ:
         return "YZ";
      case GameEngine::MeshComponent::PlaneOrientation::XY:
      default:
         return "XY";
   }
}

GameEngine::MeshComponent::PlaneOrientation ParsePlaneOrientation(
   const nlohmann::json& value) {
   if (value.is_string()) {
      const std::string name = value.get<std::string>();

      if (name == "XY") {
         return GameEngine::MeshComponent::PlaneOrientation::XY;
      }

      if (name == "XZ") {
         return GameEngine::MeshComponent::PlaneOrientation::XZ;
      }

      if (name == "YZ") {
         return GameEngine::MeshComponent::PlaneOrientation::YZ;
      }
   }

   Logger::Fail("Invalid planeOrientation value: " + value.dump());
}

}

namespace GameEngine {

const char* MeshComponent::GetTypeName() const {
   return kTypeName;
}

void MeshComponent::SetSourceType(SourceType sourceType) {
   if (sourceType_ == sourceType) return;

   // ModelFileとPrimitiveは所有リソースの経路が排他的。Modelへ切り替える時は
   // 以前生成した編集可能Meshを破棄し、誤ってそちらを描画しないようにする。
   sourceType_ = sourceType;

   if (sourceType_ == SourceType::ModelFile) {
      mesh_.reset();
   }
}

void MeshComponent::SetModelAsset(const std::shared_ptr<ModelAsset>& modelAsset) {
   // Asset本体はManagerと共有し、アニメーションで変化するSkinClusterだけをEntityごとに複製する。
   modelAsset_ = modelAsset;
   assetId_ = modelAsset_ ? modelAsset_->GetAssetId() : std::string{};
   sourceType_ = SourceType::ModelFile;
   mesh_.reset();

   skinCluster_.reset();

   if (modelAsset_ && modelAsset_->HasSkinningData()) {
      // PaletteとCompute出力を共有すると複数Entityの姿勢が上書きし合うため、専用Instanceを作る。
      skinCluster_ = modelAsset_->CreateSkinClusterInstance();
   }
}

bool MeshComponent::SetModelAssetByAssetId(const std::string& assetId) {
   if (assetId.empty()) {
      SetModelAsset(nullptr);
      return true;
   }

   // ID解決と必要ならロードする責務をAssetManagerへ集約し、このComponentはパス形式を知らない。
   auto modelAsset = EngineContext::LoadModelByAssetId(assetId);

   if (!modelAsset) {
      return false;
   }

   SetModelAsset(modelAsset);
   assetId_ = assetId;
   return true;
}

const ModelAsset* MeshComponent::GetModelAsset() const {
   return sourceType_ == SourceType::ModelFile ? modelAsset_.get() : nullptr;
}

SkinCluster* MeshComponent::GetSkinCluster() {
   if (sourceType_ != SourceType::ModelFile) {
      return nullptr;
   }

   // 姿勢の更新先はObject固有Instanceだけに限定し、共有アセットを変更しない。
   if (skinCluster_) {
      return &(*skinCluster_);
   }

   return nullptr;
}

const SkinCluster* MeshComponent::GetSkinCluster() const {
   if (sourceType_ != SourceType::ModelFile) {
      return nullptr;
   }

   if (skinCluster_) {
      return &(*skinCluster_);
   }

   return modelAsset_ ? modelAsset_->GetSkinCluster() : nullptr;
}

nlohmann::json MeshComponent::Serialize() const {
   // 現在選択していないPrimitiveパラメーターも保存し、種類を行き来しても調整値を失わないようにする。
   return nlohmann::json{{"sourceType", ToSourceTypeName(sourceType_)}, {"reverseFaces", reverseFaces_},
      {"assetId", sourceType_ == SourceType::ModelFile ? assetId_ : std::string{}},
      {"primitiveType", ToPrimitiveTypeName(primitiveType_)},
      {"planeOrientation", ToPlaneOrientationName(planeOrientation_)}, {"quadSize", {quadSize_.x, quadSize_.y}},
      {"quadAnchorPoint", {quadAnchorPoint_.x, quadAnchorPoint_.y}}, {"flipX", flipX_}, {"flipY", flipY_},
      {"originY", originY_}, {"ringInnerRadius", ringInnerRadius_}, {"ringOuterRadius", ringOuterRadius_},
      {"ringSegments", ringSegments_}, {"sphereRadius", sphereRadius_}, {"sphereStacks", sphereStacks_},
      {"sphereSlices", sphereSlices_}, {"boxSize", {boxSize_.x, boxSize_.y, boxSize_.z}},
      {"cylinderTopRadius", cylinderTopRadius_}, {"cylinderBottomRadius", cylinderBottomRadius_},
      {"cylinderHeight", cylinderHeight_}, {"cylinderSegments", cylinderSegments_}, {"coneRadius", coneRadius_},
      {"coneHeight", coneHeight_}, {"coneSegments", coneSegments_}, {"circleRadius", circleRadius_},
      {"circleSegments", circleSegments_}, {"planeWidth", planeWidth_}, {"planeDepth", planeDepth_},
      {"planeWidthSegments", planeWidthSegments_}, {"planeDepthSegments", planeDepthSegments_},
      {"torusMajorRadius", torusMajorRadius_}, {"torusMinorRadius", torusMinorRadius_},
      {"torusMajorSegments", torusMajorSegments_}, {"torusMinorSegments", torusMinorSegments_},
      {"triangleV0", {triangleV0_.x, triangleV0_.y, triangleV0_.z}},
      {"triangleV1", {triangleV1_.x, triangleV1_.y, triangleV1_.z}},
      {"triangleV2", {triangleV2_.x, triangleV2_.y, triangleV2_.z}}};
}

nlohmann::json MeshComponent::GetSharedParameters() const {
   return ExtractSharedParameters({});
}

void MeshComponent::Deserialize(const nlohmann::json& data) {
   ReadParameters(data, true);
}

void MeshComponent::ApplySharedParameters(const nlohmann::json& data) {
   ReadParameters(data, false);
}

void MeshComponent::ReadParameters(const nlohmann::json& data, [[maybe_unused]] bool initializeRuntime) {
   if (!data.is_object()) return;

   if (data.contains("sourceType")) {
      sourceType_ = ParseSourceType(data.at("sourceType"));
   }

   if (data.contains("reverseFaces") && data.at("reverseFaces").is_boolean()) {
      reverseFaces_ = data.at("reverseFaces").get<bool>();
   }

   // Sourceを先に確定し、ModelFile時だけAssetを解決する。Primitiveの古いassetIdを誤ロードしない。
   if (sourceType_ == SourceType::ModelFile && data.contains("assetId") && data.at("assetId").is_string()) {
      const std::string assetId = data.at("assetId").get<std::string>();

      if (!assetId.empty() && (initializeRuntime || assetId != GetAssetId())) {
         if (!SetModelAssetByAssetId(assetId)) {
            throw std::runtime_error("Could not load model parameter asset: " + assetId);
         }
      }
   }

   if (data.contains("primitiveType")) {
      primitiveType_ = ParsePrimitiveType(data.at("primitiveType"));
   }

   if (data.contains("planeOrientation")) {
      planeOrientation_ = ParsePlaneOrientation(data.at("planeOrientation"));
   }

   Vector2 value = quadSize_;

   if (ReadVector2(data, "quadSize", value)) {
      quadSize_ = value;
   }

   value = quadAnchorPoint_;

   if (ReadVector2(data, "quadAnchorPoint", value)) {
      quadAnchorPoint_ = value;
   }

   if (data.contains("flipX") && data.at("flipX").is_boolean()) {
      flipX_ = data.at("flipX").get<bool>();
   }

   if (data.contains("flipY") && data.at("flipY").is_boolean()) {
      flipY_ = data.at("flipY").get<bool>();
   }

   // 生成アルゴリズムが除算や面生成に使う値を読み込み境界で制限し、壊れたJSONから退化面を作らない。
   auto readFloat = [&data](const char* key, float& destination, float minimum) {
      if (data.contains(key) && data.at(key).is_number()) {
         destination = std::max(data.at(key).get<float>(), minimum);
      }
   };
   auto readSegments = [&data](const char* key, uint32_t& destination, uint32_t minimum) {
      if (data.contains(key) && data.at(key).is_number_unsigned()) {
         destination = std::max(data.at(key).get<uint32_t>(), minimum);
      }
   };

   if (data.contains("originY") && data.at("originY").is_number()) {
      originY_ = std::clamp(data.at("originY").get<float>(), 0.0f, 1.0f);
   }

   // 外半径は現在の内半径以上を要求するため、内半径を先に復元する順序を維持する。
   readFloat("ringInnerRadius", ringInnerRadius_, 0.0f);
   readFloat("ringOuterRadius", ringOuterRadius_, ringInnerRadius_);
   readSegments("ringSegments", ringSegments_, 3);
   readFloat("sphereRadius", sphereRadius_, 0.001f);
   readSegments("sphereStacks", sphereStacks_, 2);
   readSegments("sphereSlices", sphereSlices_, 3);

   if (ReadVector3(data, "boxSize", boxSize_)) {
      boxSize_.x = std::max(boxSize_.x, 0.001f);
      boxSize_.y = std::max(boxSize_.y, 0.001f);
      boxSize_.z = std::max(boxSize_.z, 0.001f);
   }

   readFloat("cylinderTopRadius", cylinderTopRadius_, 0.0f);
   readFloat("cylinderBottomRadius", cylinderBottomRadius_, 0.0f);
   readFloat("cylinderHeight", cylinderHeight_, 0.001f);
   readSegments("cylinderSegments", cylinderSegments_, 3);
   readFloat("coneRadius", coneRadius_, 0.001f);
   readFloat("coneHeight", coneHeight_, 0.001f);
   readSegments("coneSegments", coneSegments_, 3);
   readFloat("circleRadius", circleRadius_, 0.001f);
   readSegments("circleSegments", circleSegments_, 3);
   readFloat("planeWidth", planeWidth_, 0.001f);
   readFloat("planeDepth", planeDepth_, 0.001f);
   readSegments("planeWidthSegments", planeWidthSegments_, 1);
   readSegments("planeDepthSegments", planeDepthSegments_, 1);
   readFloat("torusMajorRadius", torusMajorRadius_, 0.001f);
   readFloat("torusMinorRadius", torusMinorRadius_, 0.001f);
   readSegments("torusMajorSegments", torusMajorSegments_, 3);
   readSegments("torusMinorSegments", torusMinorSegments_, 3);
   ReadVector3(data, "triangleV0", triangleV0_);
   ReadVector3(data, "triangleV1", triangleV1_);
   ReadVector3(data, "triangleV2", triangleV2_);

   // 既に遅延生成済みのPrimitiveだけ即時再生成する。未使用ComponentのGPU確保は先送りする。
   if (mesh_ && sourceType_ == SourceType::Primitive) {
      CreateMesh();
   } else if (sourceType_ == SourceType::ModelFile) {
      mesh_.reset();
   }
}

#ifdef USE_IMGUI
void MeshComponent::DrawInspector() {
   auto tr = [](const char* japanese, const char* english) { return ImGuiHelper::Localize({japanese, english}); };

   const std::string header = MakeObjectComponentHeaderLabel(GetTypeName());

   if (!GameEngine::DrawParameterInspectorHeader(header.c_str())) return;

   const char* sourceTypeItems[] = {tr("モデルファイル", "Model File"), tr("プリミティブ", "Primitive")};
   std::int32_t sourceTypeIndex = static_cast<std::int32_t>(sourceType_);

   if (ImGui::Combo(tr("メッシュ種別", "Mesh Source"), &sourceTypeIndex, sourceTypeItems, 2)) {
      SetSourceType(static_cast<SourceType>(sourceTypeIndex));
   }

   ImGui::Checkbox(tr("表裏を反転", "Reverse Faces"), &reverseFaces_);

   if (sourceType_ == SourceType::ModelFile) {
      ImGui::Text("%s: %s", tr("アセットID", "Asset ID"), assetId_.empty() ? tr("なし", "None") : assetId_.c_str());
      ImGui::Text(
         "%s: %s", tr("状態", "Status"), modelAsset_ ? tr("読み込み済み", "Loaded") : tr("未読み込み", "Not loaded"));

      if (modelAsset_) {
         ImGui::Text("%s: %s", tr("スキニング", "Skinning"),
            modelAsset_->HasSkinningData() ? tr("あり", "Available") : tr("なし", "None"));
      }

      std::string nextAssetId = assetId_;

      if (EditorUI::AssetReference(tr("モデル", "Model"), nextAssetId, EditorAssetType::Model)) {
         // 編集全体のUndoはInspectorのスナップショット経路へ集約する。
         if (!SetModelAssetByAssetId(nextAssetId)) {
            Logger::Warning("[MeshComponent] Model asset could not be loaded: " + nextAssetId);
         }
      }

      ImGui::Spacing();
      return;
   }

   // すべてのUI変更を一つのフラグへ集約し、操作ごとの部分再生成を避けてフレーム末尾に一度だけ作り直す。
   bool meshChanged = false;
   const auto* definition = PrimitiveMeshFactory::Find(primitiveType_);

   if (ImGui::BeginCombo(tr("プリミティブ", "Primitive"), definition ? definition->name : "Unknown")) {
      for (const auto& candidate : PrimitiveMeshFactory::GetDefinitions()) {
         const bool selected = candidate.type == primitiveType_;

         if (ImGui::Selectable(candidate.name, selected)) {
            primitiveType_ = candidate.type;
            definition = &candidate;
            meshChanged = true;
         }

         if (selected) {
            ImGui::SetItemDefaultFocus();
         }
      }

      ImGui::EndCombo();
   }

   // 同じ生成関数を任意平面へ射影できる形状だけにOrientation設定を表示する。
   if (definition && definition->supportsPlaneOrientation) {
      const char* orientationItems[] = {"XY", "XZ", "YZ"};
      std::int32_t orientationIndex = static_cast<std::int32_t>(planeOrientation_);

      if (ImGui::Combo(tr("生成平面", "Plane Orientation"), &orientationIndex, orientationItems, 3)) {
         planeOrientation_ = static_cast<PlaneOrientation>(orientationIndex);
         meshChanged = true;
      }
   }

   // 立体形状のY方向原点だけを0～1で移動し、地面置き/中心基準をTransform変更なしで選べる。
   if (definition && definition->supportsOriginY) {
      meshChanged |= ImGui::SliderFloat(tr("原点Y", "Origin Y"), &originY_, 0.0f, 1.0f, "%.2f");
   }

   if (definition && definition->drawInspector) {
      meshChanged |= definition->drawInspector(*this);
   }

   if (meshChanged) {
      // UIの相互依存値を再度整合させてからMeshへ渡す。特に外半径は内半径より必ず大きくする。
      ringInnerRadius_ = std::max(ringInnerRadius_, 0.0f);
      ringOuterRadius_ = std::max(ringOuterRadius_, ringInnerRadius_ + 0.001f);
      boxSize_.x = std::max(boxSize_.x, 0.001f);
      boxSize_.y = std::max(boxSize_.y, 0.001f);
      boxSize_.z = std::max(boxSize_.z, 0.001f);
      CreateMesh();
   }

   ImGui::Spacing();
}
#endif

void MeshComponent::CreateMesh() {
   if (sourceType_ != SourceType::Primitive) {
      mesh_.reset();
      return;
   }

   auto* world = GetOwner().GetWorld();
   auto* device = world ? &world->GetGraphicsDevice() : EngineContext::GetGraphicsDevice();
   mesh_ = PrimitiveMeshFactory::Create(*this, *device->GetDevice());
}

Mesh* MeshComponent::EnsureMesh() {
   if (sourceType_ != SourceType::Primitive) {
      return nullptr;
   }

   // Serialize/Deserializeだけに使われるComponentではGPU Meshを作らず、最初の利用時まで遅延する。
   if (!mesh_) {
      CreateMesh();
   }

   return mesh_.get();
}

void MeshComponent::ApplyToMesh() {
   ApplyToMesh(mesh_.get());
}

void MeshComponent::ApplyToMesh(Mesh* mesh) const {
   if (!mesh || primitiveType_ != PrimitiveType::Quad) return;

   auto* vertexData = mesh->GetVertexData();

   if (!vertexData) return;

   // Anchorをサイズ比として各辺から引き、(0,0)=左下、(0.5,0.5)=中心のローカル座標を作る。
   float left = 0.0f - quadAnchorPoint_.x * quadSize_.x;
   float right = quadSize_.x - quadAnchorPoint_.x * quadSize_.x;
   float top = quadSize_.y - quadAnchorPoint_.y * quadSize_.y;
   float bottom = 0.0f - quadAnchorPoint_.y * quadSize_.y;

   // Sprite由来のQuadは頂点順を固定しているため、反転は位置だけを入れ替えて既存のUV更新経路を保つ。
   if (flipX_) {
      left = -left;
      right = -right;
   }

   if (flipY_) {
      top = -top;
      bottom = -bottom;
   }

   mesh->UpdateQuadPositions({Vector4(left, bottom, 0.0f, 1.0f), Vector4(left, top, 0.0f, 1.0f),
      Vector4(right, bottom, 0.0f, 1.0f), Vector4(right, top, 0.0f, 1.0f)});
}

void MeshComponent::ApplyTextureCoordinates(Texture* texture, const Vector2& leftTop, const Vector2& size) {
   // 非Quad形状はMesh生成時のUVを使う。Quad専用の4頂点更新を適用すると三角形などで範囲外になる。
   if (sourceType_ != SourceType::Primitive || primitiveType_ != PrimitiveType::Quad) return;

   Mesh* mesh = EnsureMesh();

   if (!texture || !mesh || !mesh->GetVertexData()) return;

   const DirectX::TexMetadata& metadata = texture->GetMetadata();

   if (metadata.width == 0 || metadata.height == 0) return;

   Vector2 actualTextureLeftTop = leftTop;
   Vector2 actualTextureSize = size;

   // 矩形が未指定または実テクスチャを超える場合は、テクスチャ全体を使用する。
   if (actualTextureSize.x <= 0.0f || actualTextureSize.y <= 0.0f ||
       actualTextureSize.x > static_cast<float>(metadata.width) ||
       actualTextureSize.y > static_cast<float>(metadata.height)) {
      actualTextureSize.x = static_cast<float>(metadata.width);
      actualTextureSize.y = static_cast<float>(metadata.height);
      actualTextureLeftTop = {0.0f, 0.0f};
   }

   // ピクセル単位のAtlas矩形をシェーダーが扱う0～1 UVへ正規化する。
   const float texLeft = actualTextureLeftTop.x / static_cast<float>(metadata.width);
   const float texRight = (actualTextureLeftTop.x + actualTextureSize.x) / static_cast<float>(metadata.width);
   const float texTop = actualTextureLeftTop.y / static_cast<float>(metadata.height);
   const float texBottom = (actualTextureLeftTop.y + actualTextureSize.y) / static_cast<float>(metadata.height);

   mesh->UpdateQuadTextureCoordinates(
      {Vector2(texLeft, texBottom), Vector2(texLeft, texTop), Vector2(texRight, texBottom), Vector2(texRight, texTop)});
}

}

namespace GameEngine {

void MeshComponent::SetPrimitiveType(PrimitiveType primitiveType) {
   sourceType_ = SourceType::Primitive;
   primitiveType_ = primitiveType;
}

} // namespace GameEngine
