#pragma once

#include <string_view>

namespace GameEngine {
struct FrameContext;
class Renderer;

/// @brief レンダーパスの種別
enum class RenderPassType {
   Opaque,      ///< 不透明オブジェクト（ポストプロセス前）
   Transparent, ///< 半透明オブジェクト（ポストプロセス前）
   PostEffect,  ///< ポストエフェクト + ポストプロセス後描画
};

/// @brief レンダーパスインターフェース
/// Renderer::EndFrame() がこのインターフェース経由でパスを実行する。
/// 将来のパス追加は IRenderPass を実装するだけでよい。
class IRenderPass {
public:
   /// @brief 派生パスを基底ポインター経由で安全に破棄する
   virtual ~IRenderPass() = default;

   /// @brief 前フレームの一時データをリセットする。
   virtual void BeginFrame() {}

   /// @brief 共通描画パスの実行前に、専用画像を生成し描画コマンドを登録する。
   /// @param renderer 現在の描画要求の提出先。
   /// @param ctx このフレームで共有する描画資源。
   virtual void Prepare([[maybe_unused]] Renderer& renderer, [[maybe_unused]] FrameContext& ctx) {}

   /// @brief パスを実行する
   /// @param ctx 今フレームのフレームコンテキスト
   virtual void Execute(FrameContext& ctx) = 0;

   /// @brief パス名を返す（デバッグ / ImGui 表示用）
   virtual std::string_view GetName() const = 0;

   /// @brief パス種別を返す
   virtual RenderPassType GetPassType() const = 0;
};

} // namespace GameEngine
