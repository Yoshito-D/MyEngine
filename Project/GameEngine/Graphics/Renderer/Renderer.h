#pragma once

#include <d3d12.h>
#include "GameEngine/Graphics/Pipeline/PipelineState.h"
#include "GameEngine/Graphics/Device/OffscreenRenderTarget.h"
#include "GameEngine/Graphics/Resources/Texture.h"
#include "GameEngine/Graphics/PostProcess/PostProcessManager.h"
#include "GameEngine/Graphics/Renderer/Pass/LineRenderer.h"
#include "GameEngine/Object/Sprite/Sprite.h"
#include "GameEngine/Scene/Camera/Camera.h"
#include "GameEngine/Scene/Light/PointLight.h"
#include "GameEngine/Scene/Light/SpotLight.h"
#include "GameEngine/Scene/Light/AreaLight.h"
#include "GameEngine/Window/Window.h"
#include "GameEngine/Graphics/Pipeline/ShaderManager.h"
#include "GameEngine/Graphics/Pipeline/PipelineManager.h"
#include "GameEngine/Scene/Camera/CameraManager.h"
#include "GameEngine/Graphics/Renderer/Light/LightManager.h"
#include "GameEngine/Graphics/Renderer/RenderQueue.h"
#include "GameEngine/Graphics/Renderer/Pass/ModelRenderer.h"
#include "GameEngine/Object/Model/Model.h"
#include "GameEngine/Graphics/Renderer/Pass/SpriteRenderer.h"
#include "GameEngine/Graphics/Renderer/Pass/ParticleRenderer.h"
#include "GameEngine/Graphics/Renderer/Pass/UIRenderer.h"
#include "GameEngine/Graphics/Renderer/Pass/TextRenderer.h"
#include "GameEngine/Graphics/Renderer/RenderBootstrapper.h"
#include "GameEngine/Graphics/Renderer/Pass/IRenderPass.h"
#include "GameEngine/Graphics/Renderer/Pass/FrameContext.h"
#include <memory>
#include <unordered_map>
#include <vector>
#include <optional>
#include <array>
#include <filesystem>
#include <string_view>
#include <span>
#include <functional>
#include <cstdint>

namespace GameEngine {

class UIModelComponent;
struct InputPrompt;
class UITextComponent;
class TrailComponent;
class FontManager;
struct UIElementLayout;

struct DrawSubmissionContext;
class GraphicsDevice;
class Model;
class Object;
class DirectionalLight;
class RootSignature;
class OffscreenRenderTarget;
class ParticleSystem;
class Mesh;
class AssetManager;
class Skybox;

/// @brief 描画コマンドの収集とレンダーパスの実行を統括する
class Renderer {
public:
   /// @brief サブレンダラーを未接続の状態で構築する。
   Renderer();

   ~Renderer();

   /// @brief レンダラーの初期化
   /// @param device グラフィックスデバイス
   /// @param window ウィンドウ
   /// @param cameraManager カメラ管理
   /// @param lightManager ライト管理
   /// @param assetManager アセット管理（テクスチャマネージャーを取得するため）
   void Initialize(GraphicsDevice* device, Window* window, CameraManager* cameraManager, LightManager* lightManager,
      AssetManager* assetManager = nullptr);

   /// @brief 描画先と共通UIの論理ビューポート寸法を返す。
   Vector2 GetUIViewportSize() const { return uiViewportSize_; }

   /// @brief フレームの開始時の処理
   void BeginFrame();

   /// @brief フレーム中の粒子描画がGPUシミュレーションを進められるかを指定する。
   void SetParticleSimulationEnabled(bool enabled) { simulateParticles_ = enabled; }

   /// @brief 描画先を現在のバックバッファサイズへ同期
   void SyncRenderTargetSizeToDevice();

   /// @brief 登録済みの描画要求を実行し、提示に使う最終画像を確定する。
   void EndFrame();

   /// @brief UI用のカメラでレイアウト済みの3Dモデルを描く。
   void DrawUIModel(Model& model, Texture& texture, UIModelComponent& layout, bool applyPostProcess);

   /// @brief 現在のカメラから見た軌跡を透明パスへ提出する。
   void DrawTrail(TrailComponent& trail);

   /// @brief シーン上のテキストを指定の姿勢で描画する。
   void DrawSceneText(UITextComponent& text, const Transform& pose, FontManager& fonts);

   /// @brief シーンが解決した一つのUI要素をレイアウトに沿って描画する。
   void DrawManagedUI(Object& object, const UIElementLayout& item, bool editing);

   /// @brief 描画済みの最終画像を返す。次のフレームまでは提示処理から参照できる。
   OffscreenRenderTarget& GetFrameOutput() { return *offscreenRenderTarget_; }

   /// @brief 既にバインド済みのバックバッファに最終画像を描く。
   void BlitFrameOutput();

   /// @brief モデルを描画する
   /// @param model 描画するモデル
   /// @param texture テクスチャ
   /// @param blendMode ブレンドモード（std::nulloptの場合は現在設定されているモードを使用）
   /// @param applyPostProcess ポストプロセスを適用するかどうか（デフォルト：true）
   void Draw(
      Model* model, Texture* texture, std::optional<BlendMode> blendMode = std::nullopt, bool applyPostProcess = true);

   /// @brief モデルを描画する（複数テクスチャ）
   /// @param model 描画するモデル
   /// @param textures テクスチャ配列
   /// @param blendMode ブレンドモード（std::nulloptの場合は現在設定されているモードを使用）
   /// @param applyPostProcess ポストプロセスを適用するかどうか（デフォルト：true）
   void Draw(Model* model, const std::vector<Texture*>& textures, std::optional<BlendMode> blendMode = std::nullopt,
      bool applyPostProcess = true);

   /// @brief スプライトを描画する
   /// @param sprite 描画するスプライト
   /// @param texture テクスチャ
   /// @param blendMode ブレンドモード（std::nulloptの場合は現在設定されているモードを使用）
   /// @param applyPostProcess ポストプロセスを適用するかどうか（デフォルト：true）
   void Draw(Sprite* sprite, Texture* texture, std::optional<BlendMode> blendMode = std::nullopt,
      bool applyPostProcess = true);

   /// @brief パーティクルシステムを描画する
   /// @param particleSystem 描画するパーティクルシステム
   void Draw(ParticleSystem* particleSystem);

   /// @brief UI用スプライトを描画する
   /// @param sprite 描画するスプライト
   /// @param texture テクスチャ
   /// @param anchorPoint アンカーポイント（描画基準点）
   /// @param blendMode ブレンドモード（std::nulloptの場合は現在設定されているモードを使用）
   /// @param applyPostProcess ポストプロセスを適用するかどうか
   /// @param screenWidth UI配置に使う論理画面幅（デフォルト：1280）
   /// @param screenHeight UI配置に使う論理画面高（デフォルト：720）
   /// @details 論理画面の縦横比とサイズを保ち、実際の出力中央へ一様拡大して描画する。
   void DrawUI(Sprite* sprite, Texture* texture, Sprite::AnchorPoint anchorPoint = Sprite::AnchorPoint::TopLeft,
      std::optional<BlendMode> blendMode = std::nullopt, bool applyPostProcess = true,
      uint32_t screenWidth = Window::kUiReferenceWidth, uint32_t screenHeight = Window::kUiReferenceHeight);

   /// @brief UTF-8文字列をスクリーンUIとして描画する
   /// @param text UTF-8文字列
   /// @param position 画面アンカーからのピクセル位置
   /// @param style フォントと表示設定
   void DrawUIText(std::string_view text, const Vector2& position, const TextStyle& style);

   /// @brief UTF-8文字列のレイアウトサイズを測定する
   /// @param text UTF-8文字列
   /// @param style フォントとレイアウト設定
   /// @return ピクセル単位の幅と高さ
   Vector2 MeasureText(std::string_view text, const TextStyle& style);

   /// @brief シーン遷移用の全画面暗転率を設定する
   /// @param opacity 0で通常表示、1で完全な黒
   void SetSceneTransitionOpacity(float opacity);

   /// @brief カメラ演出の暗転、黒帯、案内を設定する。
   /// @param opacity 0で通常表示、1で完全な黒。非有限値は0として扱う。
   /// @param letterboxProgress 0で黒帯を非表示、1で全表示。非有限値は0として扱う。
   /// @param caption 下側の黒帯に表示する案内。空なら表示しない。
   /// @param captionStyle 案内に使用するフォント、サイズ、色。
   /// @param deltaTime 案内の反転アニメーションを進める実経過時間（秒）。
   void SetCameraTransition(
      float opacity, float letterboxProgress, InputPrompt caption, const TextStyle& captionStyle, float deltaTime);

   /// @brief オーバーレイより前の描画結果へ適用するぼかし強度を設定する。
   /// @param strength 0で無効、1で最大のぼかし。非有限値は0として扱う。
   void SetOverlayBackgroundBlur(float strength);

   /// @brief 線を描画する（LineRendererに委任）
   /// @param start 開始点
   /// @param end 終了点
   /// @param color 色
   /// @param applyPostProcess ポストプロセスを適用するかどうか（デフォルト：true）
   void DrawLine(const Vector3& start, const Vector3& end, const Vector4& color, bool applyPostProcess = true);

   /// @brief スプライン曲線を描画する（LineRendererに委任）
   /// @param controlPoints 制御点のリスト
   /// @param color 色
   /// @param segmentCount セグメント数
   /// @param applyPostProcess ポストプロセスを適用するかどうか（デフォルト：true）
   void DrawSpline(const std::vector<Vector3>& controlPoints, const Vector4& color, size_t segmentCount = 10,
      bool applyPostProcess = true);

   /// @brief グリッドを描画する（LineRendererに委任）
   /// @param plane 描画する平面（デフォルト：XZ平面）
   /// @param gridSize グリッドの間隔（デフォルト：1.0f）
   /// @param thickLineInterval 太い線を描画する間隔（デフォルト：10本ごと）
   /// @param range カメラからの範囲（グリッド数、デフォルト：100）
   /// @param enableFade カメラからの距離に応じてフェードアウトするか（デフォルト：true）
   /// @param fadeDistance フェードアウトを開始する距離（デフォルト：50.0f、enableFadeがtrueの場合のみ有効）
   /// @param applyPostProcess ポストプロセスを適用するかどうか（デフォルト：true）
   void DrawGrid(GridPlane plane = GridPlane::XZ, float gridSize = 1.0f, std::int32_t thickLineInterval = 10,
      std::int32_t range = 100, bool enableFade = true, float fadeDistance = 50.0f, bool applyPostProcess = true);

   /// @brief 球を描画する
   /// @param center 中心
   /// @param radius 半径
   /// @param color 色
   /// @param applyPostProcess ポストプロセスを適用するかどうか（デフォルト：true）
   void DrawSphere(const Vector3& center, float radius, const Vector4& color, bool applyPostProcess = true);

   /// @brief 半球を描画する
   /// @param center 中心
   /// @param radius 半径
   /// @param up 上方向
   /// @param color 色
   /// @param applyPostProcess ポストプロセスを適用するかどうか（デフォルト：true）
   void DrawHemisphere(
      const Vector3& center, float radius, const Vector3& up, const Vector4& color, bool applyPostProcess = true);

   /// @brief 円錐を描画する
   /// @param apex 円錐の頂点
   /// @param radius 円周の半径
   /// @param height 円錐の高さ
   /// @param direction 円錐の向き
   /// @param color 色
   /// @param applyPostProcess ポストプロセスを適用するかどうか（デフォルト：true）
   void DrawCone(const Vector3& apex, float radius, float height, const Vector3& direction, const Vector4& color,
      bool applyPostProcess = true);

   /// @brief ボックスを描画する
   /// @param center 中心
   /// @param size サイズ
   /// @param color 色
   /// @param applyPostProcess ポストプロセスを適用するかどうか（デフォルト：true）
   void DrawBox(const Vector3& center, const Vector3& size, const Vector4& color, bool applyPostProcess = true);

   /// @brief 円を描画する
   /// @param center 中心
   /// @param radius 半径
   /// @param normal 法線
   /// @param color 色
   /// @param applyPostProcess ポストプロセスを適用するかどうか（デフォルト：true）
   void DrawCircle(
      const Vector3& center, float radius, const Vector3& normal, const Vector4& color, bool applyPostProcess = true);

   /// @brief モデルのスケルトンをデバッグ描画する
   /// @param model 描画対象モデル
   /// @param jointRadius ジョイント球の半径
   /// @param jointColor ジョイント球の色
   /// @param boneColor ジョイント接続線の色
   /// @param applyPostProcess ポストプロセスを適用するかどうか（デフォルト：true）
   void DrawSkeleton(Model* model, float jointRadius = 0.03f,
      const Vector4& jointColor = Vector4(1.0f, 0.2f, 0.2f, 1.0f),
      const Vector4& boneColor = Vector4(0.2f, 1.0f, 1.0f, 1.0f), bool applyPostProcess = false);

   /// @brief 外部システムから描画コマンドを投入する
   /// @param command サブメッシュ分割済みの型付きコマンド。配列などの所有権をキューへ移す。
   void SubmitDrawCommand(DrawCommand command);

   /// @brief スカイボックスを描画する（BeginFrame/EndFrameの間で呼ぶ）
   /// @param skybox スカイボックス
   void DrawSkybox(Skybox* skybox);

   /// @brief モデルに適用する環境テクスチャを設定する
   /// @param texture キューブマップテクスチャ（nullptrで解除）
   void SetEnvironmentTexture(Texture* texture);

   /// @brief レンダラーの終了処理
   void Finalize();

   /// @brief ブレンドモードを設定する（次の描画に使用）
   /// @param blendMode ブレンドモード
   void SetBlendMode(BlendMode blendMode);

   /// @brief 現在のブレンドモードを取得
   /// @return 現在のブレンドモード
   BlendMode GetCurrentBlendMode() const { return currentBlendMode_; }

   /// @brief PostProcessManagerを取得
   /// @return PostProcessManagerのポインタ
   const PostProcessManager* GetPostProcessManager() const { return postProcessManager_.get(); }

   /// @brief 編集・更新操作に使用するサービスへのアクセス。
   PostProcessManager* GetPostProcessManager() { return postProcessManager_.get(); }

   /// @brief ShaderManagerを取得
   /// @return ShaderManagerのポインタ
   const ShaderManager* GetShaderManager() const { return shaderManager_.get(); }

   /// @brief PipelineManagerを取得
   /// @return PipelineManagerのポインタ
   const PipelineManager* GetPipelineManager() const { return pipelineManager_.get(); }

   /// @brief 現在の描画先の形式で追加のパイプライン定義を読み込む。
   /// @param directory ルートシグネチャとPSOの定義ディレクトリ。
   /// @return 必要なすべての定義を登録できた場合はtrue。
   bool LoadPipelineDefinitions(const std::filesystem::path& directory);

   const CameraManager* GetCameraManager() const { return cameraManager_; }

   /// @brief 編集・更新操作に使用するサービスへのアクセス。
   CameraManager* GetCameraManager() { return cameraManager_; }

   const LightManager* GetLightManager() const { return lightManager_; }

   /// @brief 編集・更新操作に使用するサービスへのアクセス。
   LightManager* GetLightManager() { return lightManager_; }

   /// @brief LineRendererを取得
   /// @return LineRendererのポインタ
   const LineRenderer* GetLineRenderer() const { return lineRenderer_.get(); }

   /// @brief 編集・更新操作に使用するサービスへのアクセス。
   LineRenderer* GetLineRenderer() { return lineRenderer_.get(); }

   // ========== 描画パスの構成API ==========

   /// @brief レンダーパスを末尾に追加する
   /// @param pass 追加するパス（所有権を移譲）
   void AddPass(std::unique_ptr<IRenderPass> pass);

   /// @brief 登録済みの描画パスを名前で探す。未登録の場合はnullptr。
   IRenderPass* FindPass(std::string_view name) const;

   /// @brief 登録済みのレンダーパスをすべてクリアする
   /// @note GPUが既存パスの資源を使い終えたフレーム境界で呼ぶ。
   void ClearPasses();

   /// @brief 共通の描画パス（不透明・半透明・ポストエフェクト）を構築する。
   /// @note GPU完了後に呼ぶ。影用資源の初期化に失敗した場合は影パスだけを省く。
   void BuildDefaultPasses();

private:
   GraphicsDevice* device_ = nullptr;       ///< GPUリソースや描画コマンドの生成に使うデバイスへの参照。
   CameraManager* cameraManager_ = nullptr; ///< 描画に使う出力カメラを取得する管理オブジェクトへの非所有参照。
   LightManager* lightManager_ = nullptr;   ///< 描画で参照するライトとGPU転送バッファの管理先。
   AssetManager* assetManager_ = nullptr;   ///< アセットの読み込みと共有を委譲する管理オブジェクトへの参照。

   // シェーダーとパイプライン管理
   /// @brief シェーダーのコンパイルと共有を管理するオブジェクト。
   std::unique_ptr<ShaderManager> shaderManager_ = std::make_unique<ShaderManager>();
   std::unique_ptr<PipelineManager> pipelineManager_ = std::make_unique<PipelineManager>(); ///< パイプラインマネージャーを追加。

   // 専門レンダラー
   /// @brief モデル描画コマンドを実行するレンダラー。
   std::unique_ptr<ModelRenderer> modelRenderer_ = std::make_unique<ModelRenderer>();
   /// @brief スプライト描画コマンドを実行するレンダラー。
   std::unique_ptr<SpriteRenderer> spriteRenderer_ = std::make_unique<SpriteRenderer>();
   /// @brief 粒子のGPU更新と描画を実行するレンダラー。
   std::unique_ptr<ParticleRenderer> particleRenderer_ = std::make_unique<ParticleRenderer>();
   /// @brief 画面上のUIスプライトを描画するレンダラー。
   std::unique_ptr<UIRenderer> uiRenderer_ = std::make_unique<UIRenderer>();
   /// @brief 文字のジオメトリ生成と描画を行うレンダラー。
   std::unique_ptr<TextRenderer> textRenderer_ = std::make_unique<TextRenderer>();

   /// @brief 各パスの中間画像と入力スナップショットを管理する描画先。
   std::unique_ptr<OffscreenRenderTarget> offscreenRenderTarget_ = std::make_unique<OffscreenRenderTarget>();
   /// @brief ギズモや補助線の描画に使うラインレンダラーへの参照。
   std::unique_ptr<LineRenderer> lineRenderer_ = std::make_unique<LineRenderer>();
   /// @brief ポストエフェクト適用後の補助線を描くレンダラー。
   std::unique_ptr<LineRenderer> postProcessLineRenderer_ = std::make_unique<LineRenderer>();

   // PostProcessManagerで置き換え
   /// @brief ポストエフェクトの設定と適用順を管理するオブジェクト。
   std::unique_ptr<PostProcessManager> postProcessManager_ = std::make_unique<PostProcessManager>();

   // UI描画専用カメラ
   std::unique_ptr<Camera> uiCamera_ = std::make_unique<Camera>(); ///< UI描画の基準とする平行投影カメラ。
   /// @brief 奥行きを持つUIモデルを描く透視投影カメラ。
   std::unique_ptr<Camera> perspectiveUiCamera_ = std::make_unique<Camera>();
   void DrawCameraLetterbox();
   Vector2 uiViewportSize_ = {
      static_cast<float>(Window::kUiReferenceWidth), static_cast<float>(Window::kUiReferenceHeight)};

   // 描画コマンドリスト（レンダーパス別）
   bool simulateParticles_ = false; ///< フレーム中に粒子のシミュレーションを進めるか。
   RenderQueue renderQueue_; ///< フレーム内コマンドを描画段階ごとに所有するキュー。

   BlendMode currentBlendMode_ = BlendMode::kBlendModeNormal; ///< 現在のブレンドモード。
   std::string currentPipelineName_; ///< 現在のコマンドリストへ設定済みと記録したパイプライン名。
   /// @brief 現在設定済みと記録したパイプラインのブレンド方式。
   BlendMode currentPipelineBlendMode_ = BlendMode::kBlendModeNormal;
   /// @brief 現在の環境マッピング用キューブマップSRV。
   D3D12_GPU_DESCRIPTOR_HANDLE activeEnvironmentTextureSrvHandle_ = {};

   struct SceneTransitionConstants {
      float opacity = 0.0f;        ///< 影の濃さ（0～1）。
      float blurDirection[2] = {}; ///< シーン遷移でぼかしを適用する画面上の方向。
      uint32_t applyComposite = 0; ///< ぼかし結果へ暗転合成も適用するかどうか。
   };

   /// @brief シーン遷移の横方向ぼかし設定を保持するバッファ。
   Microsoft::WRL::ComPtr<ID3D12Resource> sceneTransitionHorizontalConstantBuffer_;
   /// @brief 横方向ぼかし用定数バッファの永続Map先。
   SceneTransitionConstants* sceneTransitionHorizontalConstants_ = nullptr;
   /// @brief 縦方向ぼかしと暗転合成に使う所有定数バッファ。
   Microsoft::WRL::ComPtr<ID3D12Resource> sceneTransitionConstantBuffer_;
   SceneTransitionConstants* sceneTransitionConstants_ = nullptr; ///< 縦方向ぼかし・暗転用定数バッファの永続Map先。
   float sceneTransitionOpacity_ = 0.0f;                          ///< シーン遷移の暗転量。0で通常表示、1で完全な暗転。
   float cameraTransitionOpacity_ = 0.0f;                         ///< カメラ演出が所有する暗転量。
   float letterboxProgress_ = 0.0f;                               ///< 黒帯の表示進捗（0～1）。
   std::vector<float> letterboxKeycapInversion_;                 ///< 黒帯の操作アイコンごとの反転率。
   std::string letterboxCaption_;                                ///< 下側の黒帯に重ねる案内。
   TextStyle letterboxCaptionStyle_;                              ///< 下側の黒帯に重ねる案内の表示設定。

   static constexpr size_t kBlurPassCount = 2; ///< 水平・垂直方向のぼかしを別々に実行するパス数。
   /// @brief シーン遷移の暗転定数とは独立した、オーバーレイの背景ぼかし専用の定数バッファ。
   std::array<Microsoft::WRL::ComPtr<ID3D12Resource>, kBlurPassCount> backgroundBlurConstantBuffers_;
   std::array<SceneTransitionConstants*, kBlurPassCount>
      backgroundBlurConstants_{};        ///< 各方向の定数バッファの永続Map先。
   float backgroundBlurStrength_ = 0.0f; ///< 呼び出し元が指定する背景ぼかしの強度（0～1）。

   void UpdateTransitionOpacity();

   /// @brief パイプライン名+ブレンドモードをキーにした解決済みキャッシュ
   struct PipelineHandle {
      const PipelineState* pso = nullptr; ///< 起動時に解決済みのポインタ
      bool resolved = false;              ///< 一度でも解決を試みたか
   };

   /// @brief 名前から解決した描画パイプラインハンドルのキャッシュ。
   std::unordered_map<std::string, PipelineHandle> pipelineCache_;

   /// @brief pipelineCache_ のキーを生成
   std::string MakePipelineCacheKey(const std::string& name, BlendMode mode) const;

   std::unique_ptr<Material> defaultMaterial_ = nullptr; ///< 専用指定のない描画へ適用する既定マテリアル。
   /// @brief 描画サブシステムの初期化と接続を行う所有オブジェクト。
   std::unique_ptr<RenderBootstrapper> renderBootstrapper_;

   // パス種別順で実行し、同じ種別の中では登録順を保つ。
   std::vector<std::unique_ptr<IRenderPass>> renderPasses_; ///< 実行順に並べて所有する描画パス。


   // 毎フレーム構築するフレームコンテキスト
   FrameContext frameCtx_; ///< 各描画パスへ渡す現在フレームの共有コンテキスト。


private:

   /// @brief 指定カメラでモデル描画コマンドを登録する
   void DrawModelWithCamera(
      Model* model, Texture* texture, Camera* camera, std::optional<BlendMode> blendMode, bool applyPostProcess);

   DrawSubmissionContext MakeDrawSubmissionContext();

   /// @brief フルスクリーントライアングルでテクスチャを画面に描画
   /// @param textureSrvHandle 描画するテクスチャのSRVハンドル
   void DrawFullscreenTriangle(D3D12_GPU_DESCRIPTOR_HANDLE textureSrvHandle);

   /// @brief UIを含む最終シーン画像へ遷移暗転を適用する
   void ApplySceneTransitionOverlay();

   /// @brief 指定された強度でオーバーレイの背後の描画結果をぼかす。
   void ApplyOverlayBackgroundBlur();

   /// @brief 横・縦方向の定数を用いて、共有する全画面ぼかしパイプラインを順に実行する。
   void ApplyBlurPasses(ID3D12Resource* horizontalConstants, ID3D12Resource* verticalConstants);

   /// @brief UI描画専用カメラを初期化
   void InitializeUICamera();

   /// @brief UI描画専用カメラの投影設定を描画先サイズへ同期
   void SyncUICameraToRenderTarget(uint32_t screenWidth, uint32_t screenHeight);

   /// @brief 指定したパス用のラインレンダラーを取得
   LineRenderer* SelectLineRenderer(bool applyPostProcess);

   /// @brief ラインレンダラーに蓄積されたコマンドをフラッシュ
   void FlushLineRenderer(LineRenderer* renderer, RenderPass renderPass);

   /// @brief パイプラインを設定する（全レンダラー共通）
   /// @param pipelineName パイプライン名
   /// @param blendMode ブレンドモード
   void SetPipeline(const std::string& pipelineName, BlendMode blendMode);

   /// CSなどによる外部PSO変更後に、次のグラフィックスPSO設定を強制する。
   void InvalidatePipelineBinding();
};
}
