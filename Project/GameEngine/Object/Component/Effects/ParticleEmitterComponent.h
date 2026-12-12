#pragma once

#ifdef USE_IMGUI
#include "GameEngine/Editor/IEditorInspectable.h"
#endif

#include <cstdint>
#include "GameEngine/Object/Component/Base/IObjectComponent.h"
#include "GameEngine/Math/VectorMath.h"
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace GameEngine {
class ParticleSystem;
class Texture;

/// @brief GameObject に ParticleSystem を接続するコンポーネント
/// ParticleSystem の生成・再生制御と Object トランスフォームへの追従を担う
class ParticleEmitterComponent final : public IObjectComponent
#ifdef USE_IMGUI
   , public GameEngine::IEditorInspectable
#endif
{
public:
   /// @brief シーン保存とファクトリ検索で使うコンポーネント型名。
   static constexpr const char* kTypeName = "ParticleEmitterComponent";
   /// @brief エディターに表示する日本語名と英語名。
   static constexpr ComponentDisplayName kDisplayName{"パーティクルエミッター", "Particle Emitter"};
   const char* GetTypeName() const override;

   /// @brief 所有Systemを持たないエミッターを構築する。
   ParticleEmitterComponent();

   /// @brief 所有Systemを確実に停止・破棄する。
   ~ParticleEmitterComponent() override;

   // ── 追従・オフセット設定 ──────────────────────────

   /// @brief 追従・オフセット設定をまとめた構造体
   struct AttachmentConfig {
      bool followPosition = true; ///< 位置を追従するか
      bool followRotation = true; ///< 回転を追従するか
      bool followScale = true;    ///< スケールを追従するか（デフォルト on）

      Vector3 positionOffset = {0.0f, 0.0f, 0.0f}; ///< 位置オフセット
      Vector3 rotationOffset = {0.0f, 0.0f, 0.0f}; ///< 回転オフセット（ラジアン）
      Vector3 scaleOffset = {1.0f, 1.0f, 1.0f};    ///< スケールオフセット

      /// @brief シミュレーション空間
      enum class Space {
         World,
         Local
      } simulationSpace = Space::World;

      /// @brief 追従するボーン名（空文字列 = ルート TransformComponent を使用）
      std::string boneName;
   };

   // ── エミッタースロット ────────────────────────────

   /// @brief 保存・編集するスロット設定。実行中のSystemは含まない。
   struct SlotConfiguration {
      std::string jsonPath;            ///< 粒子エフェクトの設定を読み込むJSONファイルパス。
      AttachmentConfig attachConfig;   ///< 追従先のボーン・変換成分・オフセットの設定。
      bool autoPlay = true;            ///< 接続または有効化したときに自動再生するかどうか。
      bool loop = true;                ///< 終端到達後に再生を繰り返すかどうか。
      bool playOnceAndDestroy = false; ///< 1回の再生終了後にスロットを取り除くかどうか。
   };

   // ── ライフサイクル ────────────────────────────────

   /// @brief 保存されたスロットのうち、未生成でファイル指定のある粒子システムを読み込む。
   void OnAttach() override;

   /// @brief 所有する全スロットの粒子システムを停止して破棄する。
   void OnDetach() override;

   /// @brief 読み込み済みスロットのうち、自動再生が有効な粒子システムを再生する。
   void OnEnable() override;

   /// @brief 読み込み済みの全粒子システムを一時停止する。
   void OnDisable() override;

   /// @brief 距離カリングとボーン追従を評価し、放出姿勢・再生終了通知・終了スロットの削除を更新する。
   /// @details フレーム時間の引数は使用しない。粒子そのもののシミュレーションはParticleSystem側で進める。
   void Update(float) override;

   /// @brief 選択中のジョイントとエミッター位置をデバッグ描画する
   void DrawDebugAttachments() const;

   // ── スロット管理 ──────────────────────────────────

   /// @brief スロットを追加して JSON からエフェクトを読み込む
   /// @param jsonPath エフェクト JSON ファイルパス
   /// @param config   追従設定（省略時はデフォルト）
   /// @return 追加したスロットのインデックス
   std::int32_t AddSlot(const std::string& jsonPath, const AttachmentConfig& config = {});

   /// @brief スロットを削除する
   /// @param slotIndex 削除するスロットのインデックス
   void RemoveSlot(std::int32_t slotIndex);

   /// @brief 全スロットを削除する
   void ClearSlots();

   /// @brief 管理中のParticleSystemを自動描画/更新対象から外す
   void UnregisterParticleSystemsForRender();

   /// @brief スロット数を取得する
   std::int32_t GetSlotCount() const { return static_cast<std::int32_t>(slots_.size()); }

   /// @brief 実体を公開せず、指定スロットの設定を参照する。
   const SlotConfiguration* DescribeSlot(std::int32_t slotIndex) const;

   /// @brief 設定の置換とSystemの読み込み・追従・再生の同期を完了する。
   bool ConfigureSlot(std::int32_t slotIndex, const SlotConfiguration& configuration);

   /// @brief 生存粒子を維持したまま、指定スロットの新規放出を切り替える。
   void EnableEmission(std::int32_t slotIndex, bool enabled);

   /// @brief 指定スロットの描画テクスチャを切り替える。粒子や再生状態は維持する。
   /// @param slotIndex 対象スロット番号。
   /// @param texture アセット管理側が所有するテクスチャ。nullptrで未設定に戻す。
   void SetSlotTexture(std::int32_t slotIndex, Texture* texture);

   /// @brief 指定スロットが表示中の粒子を持つか調べる。
   bool HasLivingParticles(std::int32_t slotIndex) const;

   // ── 一括再生制御（全スロット） ────────────────────

   /// @brief 全スロットの再生を開始する
   void Play();

   /// @brief 全スロットを停止し、再生位置を先頭へ戻す
   void Stop();

   /// @brief 再生中の全スロットを一時停止する
   void Pause();

   /// @brief 一時停止中の全スロットを再開する
   void Resume();

   /// @brief 全スロットを先頭から再生し直す
   void Restart();

   /// @brief いずれかのスロットが再生中かを判定する
   /// @return 少なくとも1スロットが再生中の場合はtrue
   bool IsPlaying() const; ///< 少なくとも 1 スロットが再生中なら true

   /// @brief 全スロットが再生を完了したかを判定する
   /// @return 全スロットが完了している場合はtrue
   bool IsFinished() const; ///< 全スロットが終了していれば true

   // ── 個別スロット再生制御 ──────────────────────────

   /// @brief 指定スロットの再生を開始する
   void Play(std::int32_t slotIndex);

   /// @brief 指定スロットを停止し、再生位置を先頭へ戻す
   void Stop(std::int32_t slotIndex);

   /// @brief 指定スロットを一時停止する
   void Pause(std::int32_t slotIndex);

   /// @brief 指定スロットの一時停止を解除する
   void Resume(std::int32_t slotIndex);

   /// @brief 指定スロットを先頭から再生し直す
   void Restart(std::int32_t slotIndex);

   /// @brief 指定スロットが再生中かを判定する
   /// @return スロットが存在し再生中の場合はtrue
   bool IsPlaying(std::int32_t slotIndex) const;

   /// @brief 指定スロットが再生を完了したかを判定する
   /// @return スロットが存在し完了している場合はtrue
   bool IsFinished(std::int32_t slotIndex) const;

   /// @brief スロットのエミッターを指定ワールド座標に固定する
   /// @param slotIndex 対象スロット
   /// @param position ワールド位置
   /// @param rotation ワールド回転
   /// @param scale ワールドスケール
   void SetSlotWorldTransform(std::int32_t slotIndex, const Vector3& position, const Quaternion& rotation,
      const Vector3& scale = {1.0f, 1.0f, 1.0f});

   /// @brief 保存済みの追従設定を維持したまま、次の追従更新まで放出姿勢を上書きする。
   /// @param slotIndex 対象スロット番号。
   /// @param pose エミッターのワールド空間での姿勢。
   void ApplySlotEmitterPose(std::int32_t slotIndex, const Transform& pose);

   // ── シリアライズ ──────────────────────────────────

   /// @brief パーティクルエミッターの保存対象設定をJSONへ変換する。
   /// @return エフェクトファイル・追従設定・再生条件とカリング設定を含む設定JSON。
   nlohmann::json Serialize() const override;

   /// @brief 保存JSONからパーティクルエミッターの設定を復元する。
   /// @param data エフェクトファイル・追従設定・再生条件とカリング設定を含む設定JSON。
   void Deserialize(const nlohmann::json& data) override;

   /// @brief パーティクルエミッターの共有可能な調整値をJSONで取得する。
   /// @return エフェクトファイル・追従設定・再生条件とカリング設定を含む共有設定JSON。
   nlohmann::json GetSharedParameters() const override;

   /// @brief パーティクルエミッターの共有設定を既存コンポーネントへ反映する。
   /// @param data エフェクトファイル・追従設定・再生条件とカリング設定を含む共有設定JSON。
   void ApplySharedParameters(const nlohmann::json& data) override;

#ifdef USE_IMGUI

   /// @brief パーティクルエミッターのエフェクトファイル・追従設定・再生条件とカリング設定をインスペクターで表示・編集する。
   void DrawInspector() override;
#endif

private:
   void ReadParameters(const nlohmann::json& data, bool initializeRuntime);

   struct EmitterSlot : SlotConfiguration {
      bool completionReported = false;
      /// @brief このスロットの自然終了時に一度だけ呼ばれる。
      std::function<void(std::int32_t)> onFinished;
      std::unique_ptr<ParticleSystem> particleSystem; ///< 描画・更新するParticleSystemへの参照。
   };

   EmitterSlot* GetSlot(std::int32_t slotIndex);
   const EmitterSlot* GetSlot(std::int32_t slotIndex) const;
   bool LoadSlot(EmitterSlot& slot);
   static void ApplySlotSettings(EmitterSlot& slot);
   static SlotConfiguration ValidateConfiguration(SlotConfiguration configuration);

   // ── コールバック（全スロット終了時） ──────────────

   /// @brief 全スロットが終了したとき（IsFinished() が true になったとき）に呼ばれる
   std::function<void()> onFinished;

   // ── コンポーネント共通オプション ─────────────────
   float maxCullDistance = 0.0f;     ///< カリング距離（0 = 無効）
   bool debugDrawAttachments = true; ///< ジョイントのアタッチ位置をデバッグ描画するか

   /// @brief 指定ジョイントの現在のワールド行列を取得する
   bool TryComputeJointWorldMatrix(const std::string& jointName, Matrix4x4& jointWorldMatrix) const;

   /// @brief スロット用エミッター行列を計算する
   Matrix4x4 ComputeEmitterMatrix(const AttachmentConfig& cfg) const;

   /// @brief 計算済みエミッター行列を ShapeModule の Transform に反映する
   static void ApplyEmitterToShapeModule(ParticleSystem* ps, const Matrix4x4& emitterMatrix);

   /// @brief simulationSpace を ParticleSystem 側に伝播する
   static void SyncSimulationSpace(ParticleSystem* ps, AttachmentConfig::Space space);

   std::vector<EmitterSlot> slots_; ///< 保存設定と実行中の状態を保持する再生スロット一覧。
};

} // namespace GameEngine
