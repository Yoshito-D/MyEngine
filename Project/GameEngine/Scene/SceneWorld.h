#pragma once

#include <cstdint>
#include "GameEngine/Scene/SceneObjectStore.h"
#include <memory>
#include <optional>
#include <nlohmann/json.hpp>
#include <span>
#include <string>
#include <unordered_map>
#include <vector>

namespace GameEngine {

class UISystem;
class AssetManager;
class GraphicsDevice;
class PipelineManager;
class Object;
struct SceneDrawContext;
class Renderer;
class ParticleSystem;
class ParticleSubEmitterRuntime;
class VirtualCamera;
class CinemachineBrain;

/// @brief 保存時の並びと、同じ優先度のカメラの選択順を復元するための登録位置。
struct VirtualCameraPosition {
   size_t sceneIndex; ///< ワールドが保存するカメラ一覧の位置。
   size_t brainIndex; ///< デバッグカメラを含むBrainでの登録位置。
};

/// @brief JSONシーンが所有するオブジェクトとカメラを管理する
class SceneWorld final {
public:
   /// @brief 空のシーンワールドを作成する
   /// @param assets アセットの共有元。
   /// @param device GPU資源の生成元。
   /// @param pipelines 描画パイプラインの参照先。
   SceneWorld(AssetManager& assets, GraphicsDevice& device, const PipelineManager& pipelines);

   /// @brief このワールドのGPUリソースを作成できるサービス。
   GraphicsDevice& GetGraphicsDevice() const { return device_; }

   /// @brief このワールドが共有するアセットの所有サービス。
   AssetManager& GetAssets() const { return assets_; }

   /// @brief マテリアルが参照する、このワールドのパイプライン定義。
   const PipelineManager& GetPipelines() const { return pipelines_; }

   /// @brief シーン初期化時に、カメラの登録先を明示的に関連付ける。
   void SetCameraBrain(CinemachineBrain* brain) { cameraBrain_ = brain; }

   /// @brief このワールドの出力カメラの制御元を取得する。
   CinemachineBrain* GetCameraBrain() const;

   /// @brief World内のObjectとパーティクルを一度ずつ更新してからカメラを評価する。
   /// @param deltaTime ゲーム時間の経過秒数。
   /// @param uiDeltaTime UI更新に使用する経過秒数。
   void Update(float deltaTime, float uiDeltaTime);

   /// @brief 描画キュー構築前にシーン内の有効な描画データを準備する。
   /// @param context 現在フレームの描画情報。
   void PrepareDraw(const SceneDrawContext& context);

   /// @brief 現在のワールドに属する可視オブジェクトとUIの描画要求を提出する。
   /// @param renderer フレーム内の描画要求の提出先。
   /// @param editing 編集時のUI表示規則を適用する場合はtrue。
   void SubmitDraw(Renderer& renderer, bool editing);

   /// @brief 直置き・コンポーネント所有・子エフェクトを含む、現在フレームのパーティクル一覧。
   /// @details システムの追加・解除まで有効な非所有ビュー。
   std::span<ParticleSystem* const> GetParticles() const { return particles_; }

   /// @brief シーンが所有するUI実行系を取得する。
   UISystem& GetUI() { return *uiSystem_; }

   /// @brief UI実行系を読み取り専用で取得する。
   const UISystem& GetUI() const { return *uiSystem_; }

   /// @brief 描画終了後のフレーム境界で、遅延削除した実体を解放する。
   void FinishFrame();

   /// @brief デストラクタ
   ~SceneWorld();

   /// @brief 保存シーンの形式バージョン。
   static constexpr std::int32_t kFormatVersion = 7;

   /// @brief 所有物の変更前に保存形式・型・IDを検証する。
   static bool IsValidSnapshot(const nlohmann::json& sceneData);

   /// @brief 全所有物とカメラ・描画設定を完全スナップショットとして保存する。
   nlohmann::json SerializeToJson() const;

   /// @brief 共通の生成・削除・復元ストアを取得する。
   SceneObjectStore& GetObjectStore() { return objectStore_; }

   /// @brief 共通ストアを読み取り専用で取得する。
   const SceneObjectStore& GetObjectStore() const { return objectStore_; }

   /// @brief このワールドの子エフェクト生成と寿命を管理する実行系を取得する。
   ParticleSubEmitterRuntime& GetParticleSubEmitterRuntime() { return *particleSubEmitterRuntime_; }

   /// @brief JSONからシーン全体を生成する
   /// @param sceneData シーン定義JSON
   /// @return 必須データを生成できた場合はtrue。構築失敗時は部分生成物を解除する。
   bool LoadFromJson(const nlohmann::json& sceneData);

   /// @brief 確定したワールドでのみ、実行時の参照初期化とUIの開始処理を行う。
   void Activate();

   /// @brief 共有サービスを利用できる実行中または編集中のワールドか調べる。
   bool IsActive() const { return active_; }

   /// @brief 所有するシーン要素をすべて破棄する
   void Clear();

   /// @brief 一時停止中も共通設定の更新を生存インスタンスへ反映する。
   void SynchronizeParameters();

   /// @brief 安定IDからオブジェクトを検索する
   /// @param objectId JSONに保存されたオブジェクトID
   /// @return 対応するオブジェクト。存在しない場合はnullptr
   Object* FindObjectById(const std::string& objectId);

   /// @brief 読み取り専用の対象を検索する。
   const Object* FindObjectById(const std::string& objectId) const;

   /// @brief 安定IDからパーティクルシステムを検索する
   /// @param objectId JSONに保存されたオブジェクトID
   /// @return 対応するパーティクルシステム。存在しない場合はnullptr
   ParticleSystem* FindParticleSystemById(const std::string& objectId);

   /// @brief 読み取り専用の対象を検索する。
   const ParticleSystem* FindParticleSystemById(const std::string& objectId) const;

   /// @brief 安定IDから仮想カメラを検索する
   /// @param cameraId カメラの安定ID
   /// @return 対応する仮想カメラ。存在しない場合はnullptr
   VirtualCamera* FindVirtualCamera(const std::string& cameraId);

   /// @brief 読み取り専用の対象を検索する。
   const VirtualCamera* FindVirtualCamera(const std::string& cameraId) const;

   /// @brief 保存状態から仮想カメラを構築し、設定と部品の復元が成功してからワールドへ登録する。
   /// @param snapshot 安定ID、設定、参照先IDを含むカメラの保存状態。
   /// @param position 元の登録位置。省略時は末尾に追加する。
   /// @return 登録したカメラ。ID、部品、登録位置が受理されない場合はnullptr。
   /// @throws std::exception 保存値の解釈やメモリ確保に失敗した場合。カメラは登録されない。
   VirtualCamera* RestoreVirtualCamera(
      const nlohmann::json& snapshot, std::optional<VirtualCameraPosition> position = {});

   /// @brief 指定IDの仮想カメラをワールドとBrainから取り除く。
   /// @return 削除前の両方の登録位置。カメラが存在しない場合は空。
   std::optional<VirtualCameraPosition> RemoveVirtualCamera(const std::string& id);

   /// @brief オブジェクトに割り当てられた安定IDを取得する
   /// @param object 対象オブジェクト
   /// @return 安定ID。管理対象外の場合は空文字列
   std::string GetObjectId(const Object* object) const;

   /// @brief 全要素を復元した後、指定Entity群の親子関係とComponent参照を再解決する
   /// @param objects 共通Storeに復元されたEntity
   /// @param initializeRuntime falseなら参照だけを更新する
   void ResolveReferences(const std::vector<Object*>& objects, bool initializeRuntime = true);

private:
   AssetManager& assets_;
   GraphicsDevice& device_;
   const PipelineManager& pipelines_;
   bool active_ = false; ///< シーン管理で有効化されるまで共有サービスの更新を抑止する。
   friend class ParticleSystem;
   void RegisterParticle(ParticleSystem& particle);
   void UnregisterParticle(ParticleSystem& particle);

   bool ApplySnapshot(const nlohmann::json& sceneData);
   void RestoreCameras(const nlohmann::json& sceneData);

   CinemachineBrain* cameraBrain_ = nullptr; ///< このワールドの仮想カメラを接続するBrainへの非所有参照。
   std::unique_ptr<UISystem> uiSystem_;      ///< 画面・配置・入力のシーン固有実行系。
   std::vector<ParticleSystem*> particles_; ///< 所有者から登録された、このWorldの更新・描画対象。
   SceneObjectStore objectStore_;            ///< 共通の生成・削除・復元ストア。
   std::unique_ptr<ParticleSubEmitterRuntime> particleSubEmitterRuntime_; ///< このワールド専用の子エフェクト実行系。
   std::vector<std::unique_ptr<VirtualCamera>> virtualCameras_;           ///< このワールドが所有する仮想カメラ一覧。
   /// @brief 安定カメラIDから仮想カメラを引く非所有索引。
   std::unordered_map<std::string, VirtualCamera*> virtualCamerasById_;
};

} // namespace GameEngine
