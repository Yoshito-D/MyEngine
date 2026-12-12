#include "GameEngine/pch.h"
#include "GameEngine/UI/UISystem.h"
#include "GameEngine/Scene/SceneManager.h"
#include "GameEngine/Scene/SceneWorld.h"
#include <chrono>
#include <format>
#include "GameEngine/Framework/Framework.h"
#include "GameEngine/Utility/ExportDump.h"
#include "GameEngine/Utility/D3DResourceLeakChecker.h"
#include "GameEngine/Utility/Logger.h"
#include "GameEngine/Assets/Texture/TextureCacheStartup.h"
#include "GameEngine/Assets/Audio/AudioCacheStartup.h"
#include "GameEngine/Object/Object.h"
#include "GameEngine/Scene/Camera/Camera.h"
#include "GameEngine/Scene/Light/DirectionalLight.h"
#include "GameEngine/Scene/Light/SpotLight.h"
#include "GameEngine/Effects/Particles/ParticleSystem.h"
#include "GameEngine/Object/Model/Model.h"
#include "GameEngine/Object/Object.h"
#include "GameEngine/Object/Sprite/Sprite.h"
#include "GameEngine/Object/Text/UIText.h"
#include "GameEngine/Graphics/Renderer/Light/LightDataBuffer.h"
#include "GameEngine/Object/Component/Base/ComponentRegistry.h"

namespace GameEngine {
void Framework::Initialize() {
   InitializeEngine(L"MyEngine", true, {});
}

void Framework::InitializeEngine(const wchar_t* windowTitle, bool gameplayMouseInputEnabled,
   const InputActionConfiguration& inputConfiguration, void (*registerComponents)(ComponentRegistry&)) {
   // 例外発生時にダンプを出力するハンドラを設定
   SetUnhandledExceptionFilter(ExportDump);

   // ロガーの初期化
   Logger::Initialize();
   Logger::Info(std::format(L"Engine initialization started: {}", windowTitle));
   ComponentRegistry::Initialize(registerComponents);
   Logger::Debug("Component registrations validated");

   // ウィンドウの初期化
   window_ = std::make_unique<Window>();
   window_->CreateGameWindow(
      windowTitle, WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX | WS_MAXIMIZEBOX);
   Logger::Debug("Game window created");

   // WICを利用するためWindowでCOMを初期化した後、GPUリソースの準備より先に生成する。
   PrepareStartupTextureCache();
   Logger::Debug("Startup texture cache ready");

   // デバイスの初期化
   device_ = std::make_unique<GraphicsDevice>();
   device_->Initialize(window_.get());

   // オーディオシステムの初期化（アセットマネージャーより前に初期化）
   audio_ = std::make_unique<Audio>();
   audio_->Initialize();
   Logger::Debug("Audio system initialized");

   // アセットマネージャーの初期化
   assetManager_ = std::make_unique<AssetManager>();
   assetManager_->Initialize(device_.get());
   Logger::Debug("Asset managers initialized");

   // CameraManagerとLightManagerのインスタンスを生成
   cameraManager_ = std::make_unique<CameraManager>();
   lightManager_ = std::make_unique<LightManager>();

   // 描画システムの初期化 (カメラ/ライトマネージャ、アセットマネージャを渡す)
   renderer_ = std::make_unique<Renderer>();
   renderer_->Initialize(device_.get(), window_.get(), cameraManager_.get(), lightManager_.get(), assetManager_.get());
   Logger::Debug("Renderer initialized");

#ifdef USE_IMGUI
   editorController_.Initialize(*assetManager_, *window_, *device_);
#endif

   // cameraManagerとlightManagerの初期化
   lightManager_->Initialize(*device_);

   // 入力システムの初期化
   input_ = std::make_unique<Input>();
   input_->Initialize(window_->GetInstance(), window_->GetHwnd());

   // 物理入力とゲームロジックの間にアクション層を置き、キー割り当てを一元管理する。
   inputActionService_ = std::make_unique<InputActionService>();
   inputActionService_->Initialize(*input_, inputConfiguration);

   // タイムプロファイラーの初期化
   timeProfiler_ = std::make_unique<TimeProfiler>();

   gameplayMouseInputEnabled_ = gameplayMouseInputEnabled;

   // EngineContextの参照は所有サービスが全て初期化された後に接続する。
   EngineContextInitializer initializer;
   initializer.Initialize(device_.get(), input_.get(), inputActionService_.get(), audio_.get(), renderer_.get(),
      assetManager_.get(), timeProfiler_.get(), cameraManager_.get(), lightManager_.get(), gameplayMouseInputEnabled);
#ifdef USE_IMGUI
   initializer.ConnectEditor(&editorController_);
#endif
   Logger::Info("Engine initialization complete");
}

void Framework::BeginFrame() {
   // 入力システムの更新
   input_->Update();
   inputActionService_->Update();

   // タイムプロファイラーの更新
   timeProfiler_->Update();

   // Alt + Enter でフルスクリーン切り替え
   const bool isAltPressed = input_->IsKeyPressed(KeyCode::LeftAlt) || input_->IsKeyPressed(KeyCode::RightAlt);
   const bool isEnterTriggered = input_->IsKeyTriggered(KeyCode::Enter) || input_->IsKeyTriggered(KeyCode::NumpadEnter);

   if (isAltPressed && isEnterTriggered) {
      device_->ToggleFullscreen();
   }

   // バックバッファサイズをウィンドウサイズに同期
   device_->SyncBackBufferSizeToWindow();

   // レンダーターゲットサイズをデバイスに同期
   renderer_->SyncRenderTargetSizeToDevice();

#ifdef USE_IMGUI
   editorController_.SetSession(EngineContext::GetEditorSceneSession());
   editorController_.BeginEditorFrame();
#endif

   // フレーム開始処理
   renderer_->BeginFrame();
}

void Framework::EndFrame() {
   RenderFrame(nullptr);
}

void Framework::RenderFrame(SceneWorld* world) {
#ifdef USE_IMGUI
   const bool editing = EngineContext::IsPlayModeEdit();
   const bool runtimeUpdate = EngineContext::ShouldRunRuntimeUpdate();
#else
   constexpr bool editing = false;
   constexpr bool runtimeUpdate = true;
#endif
   renderer_->SetParticleSimulationEnabled(runtimeUpdate && EngineContext::GetDeltaTime() > 0.0f);

   if (world) {
      world->PrepareDraw({cameraManager_->GetActiveCamera(), editing, *renderer_});
   }

#ifdef USE_IMGUI
   editorController_.ShowPanels();
#endif
   lightManager_->UpdateStructureBuffer();

   if (world) {
      world->SubmitDraw(*renderer_, editing);
   }

   renderer_->EndFrame();

   // 中間面への描画完了後にバックバッファを開き、エディター表示か全画面表示を行う。
   device_->PreDraw();

#ifdef USE_IMGUI
   if (!editorController_.DrawFrameOutput(
          renderer_->GetFrameOutput(), *renderer_->GetPostProcessManager(), EngineContext::IsPlaying())) {
      renderer_->BlitFrameOutput();
   }
   editorController_.EndEditorFrame(device_->GetCommandList());
#else
   renderer_->BlitFrameOutput();
#endif

   device_->PostDraw();
#ifdef USE_IMGUI
   editorController_.PresentPlatformWindows();
#endif

   // 中間リソースの解放
   assetManager_->GetTextureManager()->ReleaseIntermediateResources();
}

std::unique_ptr<SceneManager> Framework::CreateSceneManager(SceneCatalog& catalog) {
   return std::make_unique<SceneManager>(catalog, *assetManager_, *audio_, *device_, *cameraManager_, *renderer_);
}

void Framework::UpdateUIFrame(UISystem& ui, bool runtimeUpdate, float uiDeltaTime) {
   const RendererEditorController* editor = nullptr;
#ifdef USE_IMGUI
   editor = &editorController_;
#endif
   auto input = uiInputReader_.Read(
      *input_, *inputActionService_, *window_, renderer_->GetUIViewportSize(), gameplayMouseInputEnabled_, editor);
   const bool wasBlocked = ui.BlocksGameplayInput();
   input.active = input.active && runtimeUpdate;
   ui.BeginFrame(renderer_->GetUIViewportSize(), input, uiDeltaTime, runtimeUpdate);
   if (wasBlocked && !ui.BlocksGameplayInput()) {
      inputActionService_->ConsumeMenuButtons(0);
   }

   EngineContext::SetGameplayInputBlocked(ui.BlocksGameplayInput());
}

void Framework::Update() {
}

void Framework::Draw() {
}

void Framework::Finalize() {
#ifdef USE_IMGUI
   editorController_.Finalize();
#endif

   if (renderer_) {
      renderer_->Finalize();
   }

   // 借用ポインターをすべて解除してから、参照元より長く必要な資源を最後に解放する。
   EngineContextInitializer initializer;
   initializer.Reset();
   inputActionService_.reset();
   input_.reset();
   renderer_.reset();
   lightManager_.reset();
   cameraManager_.reset();
   assetManager_.reset();
   timeProfiler_.reset();

   if (device_) {
      device_->Finalize();
      device_.reset();
   }

   if (audio_) {
      audio_->Finalize();
      audio_.reset();
   }

   window_.reset();
}

void Framework::Run() {
   RunTextureCacheBuildCommandIfRequested();
   RunAudioCacheBuildCommandIfRequested();

   const auto startupStart = std::chrono::steady_clock::now();
   bool firstPresent = true;

   try {
      Initialize();

      for (;;) {
         const auto message = window_->ProcessMessage();

         if (message == Window::MessageResult::Quit) {
            break;
         }

         if (message == Window::MessageResult::CloseRequested) {
#ifdef USE_IMGUI
            editorController_.RequestApplicationClose();
#else
            break;
#endif
         }

         BeginFrame();
         Update();
         Draw();
         EndFrame();

         if (firstPresent) {
            const double milliseconds =
               std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - startupStart).count();
            Logger::Info(std::format("Startup first Present: {:.3f} ms; {} textures loaded", milliseconds,
               assetManager_->GetTextureManager()->GetLoadedTextureCount()));
            firstPresent = false;
         }
      }
   } catch (...) {
      // Presentなどで中断した場合も、送信済みコマンドが参照するシーンと描画資源を先に解放しない。
      if (device_) {
         try {
            device_->WaitForIdle();
         } catch (const std::exception& error) {
            Logger::Error(std::string("Graphics synchronization during shutdown failed: ") + error.what());
         }
      }

      try {
         Finalize();
      } catch (const std::exception& error) {
         // 起動やフレームを中断した元の例外を、終了処理の失敗で上書きしない。
         Logger::Error(std::string("Application shutdown failed: ") + error.what());
      }

      throw;
   }

   Logger::Info("Application shutdown started");
   Finalize();
   Logger::Info("Application shutdown complete");
}
}
