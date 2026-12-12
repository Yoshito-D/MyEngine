#pragma once

#include <cstdint>
#ifdef USE_IMGUI

#include "GameEngine/Editor/EditorAssetRegistry.h"
#include "GameEngine/Editor/EditorCommand.h"
#include "GameEngine/Scene/SceneWorld.h"
#include "GameEngine/Scene/SceneDefinition.h"
#include "GameEngine/Math/MathUtils.h"
#include "GameEngine/Utility/Logger.h"
#include <cstddef>
#include <filesystem>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace GameEngine {

struct CameraState;
class Object;
class ParticleSystem;

/// @brief エディタの選択・生成・保存・Undo履歴を1シーン単位で統括する
class EditorSceneContext {
public:
   /// @brief 新規保存するシーンJSONの現在の形式バージョン
   static constexpr std::int32_t kCurrentSceneFormatVersion = SceneWorld::kFormatVersion;

   /// @brief 編集するWorldを関連付け、所有権はシーンに残す。
   explicit EditorSceneContext(SceneWorld& world) : world_(&world) {}

   /// @brief ギズモで編集するトランスフォーム要素
   enum class GizmoOperation {
      Translate, ///< 平行移動
      Rotate,    ///< 回転
      Scale,     ///< 拡縮
   };

   /// @brief ギズモ軸の基準空間
   enum class GizmoMode {
      Local, ///< オブジェクト自身の回転に沿う軸
      World, ///< ワールド座標に固定された軸
   };

   /// @brief ヒエラルキーのドロップ位置
   enum class HierarchyDropPosition {
      Before, ///< 対象と同じ親の直前
      Into,   ///< 対象の末尾の子
      After,  ///< 対象と同じ親の直後
   };

   /// @brief シーン情報とアセット一覧を初期化する
   /// @param definition ロード・保存で共有するシーン名と実ファイルパス
   void Initialize(const SceneDefinition& definition);

   /// @brief シーンの実体を破棄する前に、選択中のポインターを切り離す。
   void Suspend();

   /// @brief 復元したWorldへ再接続し、必要に応じて編集履歴と未保存状態を引き継ぐ。
   void Rebind(SceneWorld& world, const SceneDefinition& definition, const nlohmann::json& data, bool preserve);

   /// @brief 選択と編集履歴を破棄して初期状態へ戻す
   void Clear();

   /// @brief 現在の編集状態をシーンJSONへ保存する
   /// @return 保存に成功した場合はtrue
   bool Save();

   /// @brief 編集状態を退避して再生用の参照を初期化する。失敗時は編集を続ける。
   /// @param snapshot 再生停止時に復元するシーンの出力先。
   /// @return 再生の準備が完了した場合はtrue。
   bool PreparePlay(nlohmann::json& snapshot);

   /// @brief World全体の完全スナップショットを構築する
   /// @return 保存可能なシーンJSON
   nlohmann::json SerializeToJson();

   /// @brief シーンJSONのヒエラルキー順を現在のオブジェクトへ適用する
   /// @param hierarchyOrderData オブジェクトIDの配列
   void ApplyHierarchyOrder(const nlohmann::json& hierarchyOrderData);

   /// @brief 現在のシーン情報に登録された保存先を取得する
   /// @return ロード時に解決したシーンJSONの実ファイルパス
   std::filesystem::path GetSceneFilePath() const;

   /// @brief 未保存の編集があるか調べる
   /// @return 保存が必要な場合はtrue
   bool IsDirty() const { return isDirty_; }

   /// @brief 現在のシーンを保存が必要な状態にする
   void MarkDirty();

   /// @brief 編集で変更された参照を再接続する
   /// @param initializeRuntime trueなら未変更でも全Componentの実行時状態を初期化する
   void RefreshReferences(bool initializeRuntime = false);

   /// @brief 保存済み状態として変更フラグを解除する
   void ClearDirty();

   /// @brief 直近の保存・読込操作の状態メッセージを取得する
   /// @return エディタ表示用メッセージ
   const std::string& GetLastStatusMessage() const { return lastStatusMessage_; }

   /// @brief Worldが所有する編集可能オブジェクトを収集する
   /// @return 階層・選択UIへ表示できるオブジェクト一覧
   std::vector<Object*> CollectEditableObjects();

   /// @brief const Contextからは編集対象を読み取り専用で列挙する。
   std::vector<const Object*> CollectEditableObjects() const;

   /// @brief 非表示指定を除く編集可能パーティクルシステムを収集する
   /// @return 階層・選択UIへ表示できるパーティクル一覧
   std::vector<ParticleSystem*> CollectEditableParticleSystems();

   /// @brief const Contextからは編集対象を読み取り専用で列挙する。
   std::vector<const ParticleSystem*> CollectEditableParticleSystems() const;

   /// @brief 指定ポインターが現在の編集対象に含まれるか、参照先を読み取らずに確認する。
   bool IsObjectAlive(const Object* object) const;

   /// @brief 指定ポインターが現在の編集対象の粒子システムか、参照先を読み取らずに確認する。
   bool IsParticleSystemAlive(const ParticleSystem* particleSystem) const;

   /// @brief 通常オブジェクトを単一選択し、パーティクル選択を解除する
   /// @param object 選択対象。nullptrで選択解除
   void SelectObject(Object* object);

   /// @brief 選択中の通常オブジェクトを取得する
   /// @return 選択対象。未選択の場合はnullptr
   Object* GetSelectedObject() { return IsObjectAlive(selectedObject_) ? selectedObject_ : nullptr; }

   /// @brief const Contextの選択状態を読み取り専用で参照する。
   const Object* GetSelectedObject() const { return IsObjectAlive(selectedObject_) ? selectedObject_ : nullptr; }

   /// @brief パーティクルを単一選択し、通常オブジェクト選択を解除する
   /// @param particleSystem 選択対象。nullptrで選択解除
   void SelectParticleSystem(ParticleSystem* particleSystem);

   /// @brief 選択中のパーティクルシステムを取得する
   /// @return 選択対象。未選択の場合はnullptr
   ParticleSystem* GetSelectedParticleSystem();

   /// @brief const Contextの選択状態を読み取り専用で参照する。
   const ParticleSystem* GetSelectedParticleSystem() const;

   /// @brief オブジェクトの親とヒエラルキー表示順を変更する
   /// @param movedObject 移動するオブジェクト
   /// @param targetObject ドロップ先。nullptrの場合はルート末尾へ移動
   /// @param dropPosition 対象の前・子・後ろのいずれへ配置するか
   /// @return 並び替えを適用できた場合はtrue
   bool ReorderObject(Object* movedObject, Object* targetObject, HierarchyDropPosition dropPosition);

   /// @brief 現在の選択対象を削除操作で扱えるか調べる
   /// @return 削除可能な選択がある場合はtrue
   bool CanDeleteSelectedObject() const;

   /// @brief 通常オブジェクトをエディタ上で削除または非表示にできるか調べる
   /// @param object 確認するオブジェクト
   /// @return 削除操作を適用できる場合はtrue
   bool CanDeleteObject(const Object* object) const;

   /// @brief パーティクルをエディタ上で削除または非表示にできるか調べる
   /// @param particleSystem 確認するパーティクル
   /// @return 削除操作を適用できる場合はtrue
   bool CanDeleteParticleSystem(const ParticleSystem* particleSystem) const;

   /// @brief ビューポート前方に描画コンポーネントを持たない空オブジェクトを作成する
   void CreateEmptyObject();

   /// @brief テクスチャを使うスプライトをビューポート前方へ配置する
   /// @param textureAssetId テクスチャのアセットID
   void CreateSpriteFromTexture(const std::string& textureAssetId);

   /// @brief ビューポート中央に編集可能なUIテキストを作成する
   void CreateUIText();

   /// @brief 編集可能なスカイボックスを作成する
   void CreateSkybox();

   /// @brief Directional Light Entityを作成する
   void CreateDirectionalLight();

   /// @brief Point Light Entityを作成する
   void CreatePointLight();

   /// @brief Spot Light Entityを作成する
   void CreateSpotLight();

   /// @brief Area Light Entityを作成する
   void CreateAreaLight();

   /// @brief 選択対象のスナップショットを複製し、重ならないよう位置をずらす
   void DuplicateSelectedObject();

   /// @brief 通常オブジェクトをUndo可能な形で削除または非表示にする
   /// @param object 削除対象
   void DeleteObject(Object* object);

   /// @brief パーティクルをUndo可能な形で削除または非表示にする
   /// @param particleSystem 削除対象
   void DeleteParticleSystem(ParticleSystem* particleSystem);

   /// @brief 現在選択中の通常オブジェクトを削除する
   void DeleteSelectedObject();

   /// @brief 種別にかかわらず現在の選択対象を削除する
   void DeleteSelection();

   /// @brief 選択中オブジェクトへ指定コンポーネントをUndo可能な形で追加する
   /// @param typeName ComponentRegistryへ登録済みの型名
   void AddComponentToSelectedObject(const std::string& typeName);

   /// @brief 選択中オブジェクトから指定コンポーネントをUndo可能な形で外す
   /// @param typeName 外すコンポーネント型名
   void RemoveComponentFromSelectedObject(const std::string& typeName);

   /// @brief 最新の編集コマンドを取り消す
   void Undo();

   /// @brief 最新の取り消し済み編集コマンドを再実行する
   void Redo();

   /// @brief 明示的なProject操作から再走査・ファイル操作を実行する。
   EditorAssetRegistry& GetAssetRegistry() { return assetRegistry_; }

   /// @brief スキャン済みアセット情報を読み取り専用で参照する。
   const EditorAssetRegistry& GetAssetRegistry() const { return assetRegistry_; }

   /// @brief 編集所有物とシーン実体のシリアライズ経路を参照する。
   const SceneObjectStore& GetObjectStore() const { return Store(); }

   /// @brief 安定IDを含む現在のObject状態を取得する。
   nlohmann::json GetObjectSnapshot(const Object* object);

   /// @brief 安定IDを含む現在のParticle状態を取得する。
   nlohmann::json GetParticleSnapshot(const ParticleSystem* particleSystem);

   /// @brief シーン所有の仮想カメラから、安定IDと部品構成を含む保存状態を取得する。
   /// @param id 対象の安定ID。空IDのDebugCameraは対象外。
   /// @return カメラの保存JSON。解決できない場合は空オブジェクト。
   nlohmann::json GetCameraSnapshot(const std::string& id) const;

   /// @brief 現在のビューを初期構図としてカメラを作成し、Undo履歴に登録する。
   /// @return 作成したカメラ。登録に失敗した場合はnullptr。
   VirtualCamera* CreateCamera(const CameraState& state);

   /// @brief シーン所有のカメラを削除し、同じID・設定・参照で復元できるよう履歴に記録する。
   bool DeleteCamera(const std::string& id);

   /// @brief 適用済み仮想カメラ編集を既存のUndo/Redo履歴へ一操作として取り込む。
   /// @param id シーン所有の仮想カメラの安定ID。
   /// @param before 操作開始時点の保存状態。
   /// @param after 操作完了時点の保存状態。
   /// @return 対象と保存状態が有効で履歴へ登録できた場合はtrue。
   bool CommitCameraEdit(const std::string& id, const nlohmann::json& before, const nlohmann::json& after);

   /// @brief 適用済みInspector編集を一回のUndoとして確定する。
   /// @param id スナップショットに含まれる安定ID。
   /// @param before 操作開始時点の状態。
   /// @param after 操作終了時点の状態。
   /// @param name 履歴へ表示する操作名。
   bool CommitObjectEdit(const std::string& id, const nlohmann::json& before, const nlohmann::json& after,
      std::string name = "Edit Object");

   /// @brief 適用済みParticle編集を一回のUndoとして確定する。
   /// @param id 編集した粒子システムの安定ID。空文字列は受け付けない。
   /// @param before 操作開始時の保存JSONオブジェクト。
   /// @param after 操作終了時の保存JSONオブジェクト。
   /// @param name Undo/Redo履歴へ表示する操作名。
   /// @return 対象が存在し、変更を履歴へ登録できた場合はtrue。変更なし・無効な保存形式ならfalse。
   bool CommitParticleEdit(const std::string& id, const nlohmann::json& before, const nlohmann::json& after,
      std::string name = "Edit Particle System");

   /// @brief 入れ子の編集をInspectorから二重記録しないため、成功した履歴変更の番号を返す。
   size_t GetEditRevision() const { return editRevision_; }

   /// @brief Undo/Redo内に古いアセットIDを保持する履歴があるか調べる。
   bool HasEditHistory() const { return CanUndo() || CanRedo(); }

   /// @brief 確定済みまたはプレビュー中の取り消せる編集があればtrueを返す。
   bool CanUndo() const { return commandStack_.CanUndo() || !parameterEditId_.empty(); }

   /// @brief やり直しできる編集があればtrueを返す。
   bool CanRedo() const { return parameterEditId_.empty() && commandStack_.CanRedo(); }

   /// @brief UI画面または部品を選択中の親へ作成する。
   void CreateUIElement(CreateObjectCommand::Kind kind);

   /// @brief 選択したUI画面をResources内のアセットへ保存する。
   bool SaveSelectedUIScreen(const std::string& assetId);

   /// @brief 正式IDのモデル・パーティクルを一操作として配置する。
   /// @param assetId スキャン済みリソース相対ID。
   /// @param parent モデルの親。nullptrでカメラ前方8単位のルート配置。Particleは親を持てない。
   /// @return 型・ロード・親検証が成功して配置された場合true。
   bool PlaceAsset(const std::string& assetId, Object* parent = nullptr);

   /// @brief 選択中のObjectまたはParticleの名前を一操作として変更する。
   /// @param name 空でない新しい名前。
   bool RenameSelectedObject(const std::string& name);

   /// @brief 編集コマンドを実行し、Undo履歴とdirty状態を一緒に記録する。
   bool CommitEdit(std::unique_ptr<IEditorCommand> command);

   /// @brief 適用済みObject姿勢の編集をUndo履歴へ記録する。無効な対象は拒否する。
   /// @param object 編集したObject。現在の編集ワールドに属する必要がある。
   /// @param before 操作開始時のローカル姿勢。
   /// @param after 適用済みのローカル姿勢。
   /// @return 編集を履歴へ記録できた場合はtrue。
   bool CommitObjectTransform(Object* object, const Transform& before, const Transform& after);

   /// @brief 適用済み粒子システム姿勢の編集をUndo履歴へ記録する。無効な対象は拒否する。
   /// @param particleSystem 編集した粒子システム。現在の編集ワールドに属する必要がある。
   /// @param before 操作開始時のエミッター姿勢。
   /// @param after 適用済みのエミッター姿勢。
   /// @return 編集を履歴へ記録できた場合はtrue。
   bool CommitParticleTransform(ParticleSystem* particleSystem, const Transform& before, const Transform& after);

   /// @brief 削除された対象の選択を解除し、音声プレビューを停止する。
   void FinishEditingFrame();

   /// @brief 反映済みの共有設定編集を、連続操作中は一つにまとめて記録する。
   /// @param id 編集した共有設定アセットID。
   /// @param before この更新の直前にアセットが保持していた値。
   /// @param after この更新でアセットに反映した値。
   /// @param active ドラッグや入力が継続している場合はtrue。
   void RecordParameterEdit(
      const std::string& id, const nlohmann::json& before, const nlohmann::json& after, bool active);

   /// @brief 編集中の共有設定を一つのUndo操作として確定する。
   void FinishParameterEdit();

   /// @brief アセット候補を再走査する。
   void RefreshAssets();

private:
   class CommandOperations final : public EditorCommandTarget {
   public:
      /// @brief 実行中のコマンドにだけ所有者の編集操作を提供する。
      explicit CommandOperations(EditorSceneContext& owner) : owner_(owner) {}

      /// @brief 現在の編集シーンで、指定IDのObjectまたは粒子システムが生存しているか調べる。
      /// @param id 対象の安定ID。
      /// @param particle 粒子システムを調べる場合はtrue、Objectの場合はfalse。
      /// @return 現在のシーン内に有効な対象があればtrue。
      bool Contains(const std::string& id, bool particle) const override;

      /// @brief 編集対象の共有設定をアセットストアで検証して反映する。
      bool ApplyParameterAsset(const std::string& id, const nlohmann::json& data) override;

      /// @brief 指定IDのObjectまたは粒子システムから、安定IDを含む保存状態を取得する。
      /// @param id 対象の安定ID。
      /// @param particle 粒子システムを取得する場合はtrue、Objectの場合はfalse。
      /// @return 対象の保存JSON。対象を解決できない場合はnull。
      nlohmann::json Capture(const std::string& id, bool particle) override;

      /// @brief 新しい要素を作成するか、保存状態から復元して選択する。
      /// @param kind 生成するObjectの種別、または粒子システムの指定。
      /// @param pose 新規生成時の配置。有限な位置・回転・スケールを指定する。
      /// @param assetId 新規生成時に使うモデル・画像・エフェクトのアセットID。
      /// @param parentId 新規Objectの親の安定ID。空文字列ならルート。
      /// @param snapshot Redo時に復元する保存JSON。オブジェクト形式でなければ新規生成する。
      /// @return 生成・復元後の安定IDを含む保存JSON。失敗時はnull。
      nlohmann::json Create(CreateObjectCommand::Kind kind, const Transform& pose, const std::string& assetId,
         const std::string& parentId, const nlohmann::json& snapshot) override;

      /// @brief 対象の保存状態・子参照・再生状態を記録し、選択を解除して削除する。
      /// @param id 削除する対象の安定ID。
      /// @param particle 粒子システムを削除する場合はtrue、Objectの場合はfalse。
      /// @param removed 取り消しに必要な削除前の状態の出力先。
      /// @return 対象が存在し、削除できた場合はtrue。
      bool Remove(const std::string& id, bool particle, RemovedEditorEntity& removed) override;

      /// @brief 削除前の保存状態から対象を復元し、子参照または粒子の再生状態と選択を戻す。
      /// @param removed 削除時に記録した保存状態・子ID・再生状態。
      /// @param particle 粒子システムを復元する場合はtrue、Objectの場合はfalse。
      /// @return 対象を復元できた場合はtrue。保存状態が無効、または復元に失敗した場合はfalse。
      bool Restore(const RemovedEditorEntity& removed, bool particle) override;

      /// @brief 安定IDから解決した既存のObjectまたは粒子システムへ保存状態を適用する。
      /// @param id 状態を変更する対象の安定ID。
      /// @param snapshot 対象に適用する保存JSON。
      /// @param particle 粒子システムを変更する場合はtrue、Objectの場合はfalse。
      /// @return 対象を解決し、保存状態を適用できた場合はtrue。
      bool ApplySnapshot(const std::string& id, const nlohmann::json& snapshot, bool particle) override;

      /// @brief カメラを復元または削除し、同じフレーム内にゲーム側の参照を再接続する。
      bool SetCameraPresent(
         const nlohmann::json& snapshot, bool present, std::optional<VirtualCameraPosition>& position) override;

      /// @brief シーンが所有する安定ID付き仮想カメラの生存を確認する。
      bool ContainsCamera(const std::string& id) const override;

      /// @brief 既存カメラへ保存状態を復元し、部品参照を再接続する。失敗時は変更前へ戻す。
      bool ApplyCameraSnapshot(const std::string& id, const nlohmann::json& snapshot) override;

      /// @brief Objectのローカル姿勢、または粒子システムの放出姿勢を一括適用する。
      /// @param id 姿勢を変更する対象の安定ID。
      /// @param pose 適用する有限な位置・回転・スケール。
      /// @param particle 粒子システムを変更する場合はtrue、Objectの場合はfalse。
      /// @return 対象へ姿勢を適用できた場合はtrue。非有限な姿勢や対象不在の場合はfalse。
      bool ApplyPose(const std::string& id, const Transform& pose, bool particle) override;

      /// @brief 対象Objectの親を変更してから、Hierarchy表示順を適用する。
      /// @param id 変更するObjectの安定ID。
      /// @param parent 新しい親の安定ID。空文字列ならルート。
      /// @param order 適用するObjectの表示順を表す安定IDの一覧。
      /// @return 対象と親を解決でき、親の変更に成功した場合はtrue。
      bool Reorder(const std::string& id, const std::string& parent, const std::vector<std::string>& order) override;

      /// @brief UI画面の子孫をまとめて配置または削除し、復元用の保存状態を返す。
      nlohmann::json ApplyUIScreen(const nlohmann::json& asset, bool remove, bool freshIds) override;

      /// @brief 保存JSONの種別に応じてObjectまたは粒子システムを復元し、選択する。
      /// @param snapshot 種別・安定ID・設定を含む対象の保存JSON。
      /// @return 復元後の実際の安定IDを反映した保存JSON。失敗時はnull。
      nlohmann::json RestoreSnapshot(const nlohmann::json& snapshot) override;

      /// @brief 指定Objectに登録済みの型名でコンポーネントを追加または削除する。
      /// @param id 変更するObjectの安定ID。
      /// @param typeName コンポーネント登録表に存在する型名。
      /// @param add 追加ならtrue、削除ならfalse。
      /// @return 追加または削除できた場合はtrue。対象不在・型名が空・変更不要の場合はfalse。
      bool ModifyComponent(const std::string& id, const std::string& typeName, bool add) override;

   private:
      Object* ResolveObject(const std::string& id) const;
      EditorSceneContext& owner_; ///< この部品の接続先となる所有オブジェクトへの参照。
   };

   void FinishCommand(bool changed);
   Transform BuildPlacementTransformInFrontOfCamera() const;
   std::string GetObjectIdForCommand(const Object* object) const;
   std::string GetParticleSystemIdForCommand(const ParticleSystem* particleSystem);
   ParticleSystem* FindParticleForCommand(const std::string& id) const;
   void SetStatus(std::string message, Logger::LogLevel level = Logger::LogLevel::Info);
   void ApplyDuplicateOffset(nlohmann::json& snapshot) const;

   SceneDefinition definition_; ///< シーン名と保存先などのシーン定義。
   /// @brief suspendedObjectId_: シーン実体の差し替え後に選択を復元するObjectの安定ID。suspendedParticleId_:
   /// シーン実体の差し替え後に選択を復元するParticleSystemの安定ID。
   std::string suspendedObjectId_, suspendedParticleId_;
   bool isDirty_ = false;                             ///< 未保存の編集があるかどうか。
   bool referencesDirty_ = true;                      ///< 編集によってコンポーネント参照の再解決が必要かどうか。
   std::string lastStatusMessage_;                    ///< 直近の保存・読込操作の状態メッセージ。
   Object* selectedObject_ = nullptr;                 ///< 選択中の編集対象Objectへの非所有参照。
   ParticleSystem* selectedParticleSystem_ = nullptr; ///< 選択中のParticleSystemへの非所有参照。
   EditorAssetRegistry assetRegistry_;                ///< アセットの一覧・再走査・ファイル操作を管理するレジストリ。
   SceneWorld* world_;                                ///< 所属シーンのオブジェクトと実行時状態を参照するワールド。

   SceneObjectStore& Store() { return world_->GetObjectStore(); }

   const SceneObjectStore& Store() const { return world_->GetObjectStore(); }

   EditorCommandStack commandStack_; ///< 編集操作のUndo・Redo履歴。
   std::string parameterEditId_; ///< 確定前の共有設定アセットID。
   nlohmann::json parameterEditBefore_; ///< 共有設定編集の開始値。
   nlohmann::json parameterEditAfter_; ///< 共有設定編集の最新の適用値。
   size_t editRevision_ = 0;         ///< 入れ子の編集をInspectorから二重記録しないため、成功した履歴変更の番号。
   std::vector<std::string> hierarchyOrder_; ///< ヒエラルキー表示順に並べた安定Entity ID。
};

} // namespace GameEngine

#endif
