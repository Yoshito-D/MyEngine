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
   const InputActionConfiguration& inputConfiguration) {
   // 例外発生時にダンプを出力するハンドラを設定
   SetUnhandledExceptionFilter(ExportDump);

   // ロガーの初期化
   Logger::Initialize();
   Logger::Info(std::format(L"Engine initialization started: {}", windowTitle));
   ComponentRegistry::GetInstance().ValidateRegistrations();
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
   editorController_.ShowPanels(*lightManager_);
#endif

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

UIInputFrame Framework::ReadUIInput() {
   UIInputFrame frame;
   auto& input = *input_;
   auto& actions = *inputActionService_;
   const Vector2 uiViewportSize = renderer_->GetUIViewportSize();
   frame.gamepadConnected = input.GetConnectedGamepadCount() != 0;
   Vector2 origin{};
   Vector2 size{};
   bool focused = false;
   bool clientCoordinates = false;

#ifdef USE_IMGUI
   if (editorController_.UsesDockedView()) {
      const auto& view = editorController_.GetGameView();
      origin = view.origin;
      size = view.size;
      focused = view.focused;
      clientCoordinates = view.clientCoordinates;
   } else
#endif
   {
      const auto hwnd = window_->GetHwnd();
      RECT rectangle{};
      GetClientRect(hwnd, &rectangle);
      POINT screenOrigin{};
      ClientToScreen(hwnd, &screenOrigin);
      origin = {static_cast<float>(screenOrigin.x), static_cast<float>(screenOrigin.y)};
      size = {static_cast<float>(rectangle.right), static_cast<float>(rectangle.bottom)};
      focused = hwnd && GetForegroundWindow() == hwnd;
   }

   DWORD foregroundProcess = 0;
   GetWindowThreadProcessId(GetForegroundWindow(), &foregroundProcess);
   frame.active =
      foregroundProcess == GetCurrentProcessId() && focused && size.x > 0.0f && size.y > 0.0f;

   // 無効時はポインターの全フィールドを空に保ち、ホバーによるフォーカス移動や方向入力の遮断も防ぐ。
   if (gameplayMouseInputEnabled_) {
      POINT pointer{};
      GetCursorPos(&pointer);
      // Viewports無効時のImGui座標はクライアント座標であり、デスクトップ座標を直接引かない。
      if (clientCoordinates) {
         const auto client = input.GetMouseScreenPosition();
         pointer = {static_cast<LONG>(client.x), static_cast<LONG>(client.y)};
      }
      const Vector2 local{
         static_cast<float>(pointer.x) - origin.x, static_cast<float>(pointer.y) - origin.y};
      frame.pointerInside =
         frame.active && local.x >= 0.0f && local.y >= 0.0f && local.x < size.x && local.y < size.y;

      if (frame.active) {
         frame.pointer = {local.x * uiViewportSize.x / size.x, local.y * uiViewportSize.y / size.y};
      }

      frame.pointerMoved = frame.pointer.x != previousUIPointer_.x || frame.pointer.y != previousUIPointer_.y;
      previousUIPointer_ = frame.pointer;
      frame.pointerDown = input.IsMousePressed(MouseButton::Left);
      frame.pointerPressed = input.IsMouseTriggered(MouseButton::Left);
      frame.pointerReleased = input.IsMouseReleased(MouseButton::Left);
   }

   frame.confirm = actions.GetActionState("UI", "UI.Confirm").triggered;
   frame.cancel = actions.GetActionState("UI", "UI.Cancel").triggered;
   frame.vertical = actions.GetActionState("UI", "UI.Navigate").value.x;
   frame.horizontal = actions.GetActionState("UI", "UI.NavigateHorizontal").value.x;
   const bool tab = input.IsKeyTriggered(KeyCode::Tab);
   const bool shift = input.IsKeyPressed(KeyCode::LeftShift) || input.IsKeyPressed(KeyCode::RightShift);
   frame.next = tab && !shift;
   frame.previous = tab && shift;
   return frame;
}

void Framework::UpdateUIFrame(UISystem& ui, bool runtimeUpdate, float uiDeltaTime) {
   auto input = ReadUIInput();
   input.active = input.active && runtimeUpdate;
   ui.BeginFrame(renderer_->GetUIViewportSize(), input, uiDeltaTime, runtimeUpdate);
   if (ui.BlocksGameplayInput()) {
      waitForGameplayInputRelease_ = true;
   } else if (waitForGameplayInputRelease_) {
      bool held = inputActionService_->HasHeldActions();
      constexpr std::uint32_t kDirectInputKeyCount = 256;
      for (std::uint32_t key = 0; key < kDirectInputKeyCount; ++key) {
         held = held || input_->IsKeyPressed(static_cast<std::uint8_t>(key));
      }

      if (gameplayMouseInputEnabled_) {
         for (const auto button : {MouseButton::Left, MouseButton::Right, MouseButton::Middle}) {
            held = held || input_->IsMousePressed(button);
         }
      }

      waitForGameplayInputRelease_ = held;
   }
   EngineContext::SetGameplayInputBlocked(ui.BlocksGameplayInput() || waitForGameplayInputRelease_);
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
