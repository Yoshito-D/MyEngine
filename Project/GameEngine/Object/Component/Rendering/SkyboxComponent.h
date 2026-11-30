#pragma once

#ifdef USE_IMGUI
#include "GameEngine/Editor/IEditorInspectable.h"
#endif

#include "GameEngine/Object/Component/Base/IObjectComponent.h"
#include "GameEngine/Math/VectorMath.h"
#include <functional>
#include <string>

namespace GameEngine {
class TextureManager;
class Texture;

/// @brief Skybox固有のキューブマップと色を保持するコンポーネント
class SkyboxComponent final : public IObjectComponent
#ifdef USE_IMGUI
   , public GameEngine::IEditorInspectable
#endif
{
public:
   /// @brief シーン保存とファクトリ検索で使うコンポーネント型名。
   static constexpr const char* kTypeName = "SkyboxComponent";
   /// @brief エディターに表示する日本語名と英語名。
   static constexpr ComponentDisplayName kDisplayName{"スカイボックス", "Skybox"};

   /// @brief キューブマップを取得するアセット管理を指定する。
   explicit SkyboxComponent(TextureManager& textures);

   /// @brief コンポーネントの型名を取得する
   /// @return SkyboxComponent
   const char* GetTypeName() const override;

   /// @brief 使用するキューブマップテクスチャを設定する
   /// @param texture キューブマップテクスチャ。2Dテクスチャは受け付けない
   /// @note Textureの所有権は移動せず、名前と非所有ポインターを保持する
   void SetTexture(Texture* texture);

   /// @brief 使用するキューブマップをアセット名で設定する
   /// @param textureName キューブマップのアセット名
   /// @details 現在のキャッシュを破棄して解決を試み、未解決なら後続のGetTextureで再試行する
   void SetTextureName(const std::string& textureName);

   /// @brief 使用中のキューブマップテクスチャを取得する
   /// @return 解決済みテクスチャ。未設定または不正ならnullptr
   /// @details 未解決のtextureNameがあればアセット管理から解決し、Cubemapだけをキャッシュする
   Texture* GetTexture() const;

   /// @brief 使用中のキューブマップ名を取得する
   /// @return キューブマップのアセット名
   const std::string& GetTextureName() const { return textureName_; }

   /// @brief スカイボックスの乗算色を設定する
   /// @param color RGBA色
   void SetColor(const Vector4& color) { color_ = color; }

   /// @brief スカイボックスの乗算色を取得する
   /// @return RGBA色
   const Vector4& GetColor() const { return color_; }

   /// @brief 設定をJSONへ保存する
   /// @return 保存用JSON
   nlohmann::json Serialize() const override;

   /// @brief JSONから設定を復元する
   /// @param data 保存済みJSON
   void Deserialize(const nlohmann::json& data) override;

   /// @brief スカイボックスの共有可能な調整値をJSONで取得する。
   /// @return 背景に使うテクスチャ名と色を含む共有設定JSON。
   nlohmann::json GetSharedParameters() const override;

   /// @brief スカイボックスの共有設定を既存コンポーネントへ反映する。
   /// @param data 背景に使うテクスチャ名と色を含む共有設定JSON。
   void ApplySharedParameters(const nlohmann::json& data) override;

#ifdef USE_IMGUI

   /// @brief スカイボックス設定のインスペクターを描画する
   void DrawInspector() override;
#endif

private:
   void ReadParameters(const nlohmann::json& data, bool initializeRuntime);

   TextureManager& textures_; ///< キューブマップを解決する所有サービス。

   mutable Texture* texture_ = nullptr;       ///< 描画に使用するテクスチャへの非所有参照。
   std::string textureName_;                  ///< 使用中のキューブマップ名。
   Vector4 color_ = {1.0f, 1.0f, 1.0f, 1.0f}; ///< スカイボックスの乗算色。
};

} // namespace GameEngine
