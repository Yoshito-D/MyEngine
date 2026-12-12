#include "GameEngine/pch.h"
#include <filesystem>
#include "GameEngine/Graphics/Renderer/RenderBootstrapper.h"
#include "GameEngine/Graphics/Device/GraphicsDevice.h"
#include "GameEngine/Graphics/Device/OffscreenRenderTarget.h"
#include "GameEngine/Assets/AssetManager.h"
#include "GameEngine/Window/Window.h"
#include "GameEngine/Graphics/Pipeline/ShaderManager.h"
#include "GameEngine/Graphics/Pipeline/PipelineManager.h"
#include "GameEngine/Graphics/Renderer/Pass/ModelRenderer.h"
#include "GameEngine/Graphics/Renderer/Pass/SpriteRenderer.h"
#include "GameEngine/Graphics/Renderer/Pass/ParticleRenderer.h"
#include "GameEngine/Graphics/Renderer/Pass/UIRenderer.h"
#include "GameEngine/Graphics/Renderer/Pass/TextRenderer.h"
#include "GameEngine/Graphics/Renderer/Pass/LineRenderer.h"
#include "GameEngine/Graphics/PostProcess/PostProcessManager.h"
#include "GameEngine/Scene/Camera/Camera.h"
#include "GameEngine/Utility/Logger.h"

namespace GameEngine {
namespace {
constexpr size_t kLineRendererCapacity = 100000;
}

bool RenderBootstrapper::Initialize(const RenderBootstrapContext& context) const {
   // 後続パスが参照する描画形式を確定するため、オフスクリーンターゲットを最初に生成する。
   context.offscreenRenderTarget->Initialize(context.device);

   // 作業ディレクトリにかかわらず、実行ファイルと同じ構成のコンパイル済みシェーダーを使う。
   constexpr DWORD kMaxModulePath = 32768;
   std::wstring executable(kMaxModulePath, L'\0');
   const DWORD length = GetModuleFileNameW(nullptr, executable.data(), kMaxModulePath);

   if (!length || length >= kMaxModulePath) {
      Logger::Error("Cannot resolve shader directory beside executable");
      return false;
   }

   executable.resize(length);
   const auto shaders = std::filesystem::path(executable).parent_path() / "Resources/engine/shaders";

   if (!context.shaderManager->Initialize(shaders.wstring())) {
      Logger::Error("[RenderBootstrapper] Failed to load compiled shaders.");
      return false;
   }

   context.pipelineManager->Initialize(context.device, context.shaderManager);

   // 各レンダラーへ共有サービスを先に注入し、PSO定義ロード後すぐ描画可能な状態にする。
   context.modelRenderer->Initialize(context.device, context.pipelineManager, context.assetManager);
   context.spriteRenderer->Initialize(context.device, context.pipelineManager);
   context.particleRenderer->Initialize(context.device, context.pipelineManager);

   if (!context.pipelineManager->LoadPipelineDefinitions(context.offscreenRenderTarget->GetFormat())) {
      Logger::Error("[RenderBootstrapper] Failed to load pipeline definitions from directories.");

      return false;
   } else {
      Logger::Info("Pipeline definitions loaded.");
   }

   if (!context.textRenderer->Initialize(
          context.device, context.pipelineManager, context.assetManager->GetFontManager())) {
      Logger::Error("[RenderBootstrapper] Failed to initialize the text renderer.");
      return false;
   }

   context.lineRenderer->Initialize(context.device->GetDevice(), kLineRendererCapacity);
   context.postProcessLineRenderer->Initialize(context.device->GetDevice(), kLineRendererCapacity);

   context.uiRenderer->Initialize(
      context.device, context.pipelineManager, context.uiCamera, context.spriteRenderer, context.lightManager);

   context.postProcessManager->Initialize(
      context.device, context.offscreenRenderTarget, context.pipelineManager, *context.assetManager->GetTextureManager());

   // ポストプロセスはPSOと中間ターゲットの両方を必要とするため、共通描画基盤の後にレジストリを読む。
   if (!context.postProcessManager->LoadEffectsFromJson(L"resources/engine/postprocess/postprocess_registry.json")) {
      Logger::Error("[RenderBootstrapper] Failed to load post-process effects from JSON registry.");
      return false;
   }

   Logger::Info("Successfully loaded post-process effects from JSON");

   return true;
}

}
