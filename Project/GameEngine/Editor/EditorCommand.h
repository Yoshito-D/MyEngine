#pragma once

#ifdef USE_IMGUI

#include "GameEngine/Math/MathUtils.h"
#include "GameEngine/Scene/SceneWorld.h"
#include <cstddef>
#include <memory>
#include <nlohmann/json.hpp>
#include <string>
#include <deque>
#include <vector>

namespace GameEngine {

class EditorCommandTarget;
class Object;
class ParticleSystem;

/// @brief 削除の取り消しに必要な保存状態と子IDを保持する。
struct RemovedEditorEntity {
   nlohmann::json snapshot;           ///< Undo・再構築に使う対象の完全な保存状態。
   std::vector<std::string> childIds; ///< 親子関係の復元時に再接続する子の安定ID。
   bool wasPlaying = false;           ///< 削除または切り替え前に再生中だったかどうか。
};

/// @brief エディタ操作を実行・取り消し可能な形で表すコマンドインターフェース
class IEditorCommand {
public:
   /// @brief 派生コマンドを基底ポインターから安全に破棄する
   virtual ~IEditorCommand() = default;

   /// @brief コマンドを実行またはRedoする
   /// @param context 操作対象のエディタシーン
   /// @return 操作を適用できた場合はtrue
   virtual bool Execute(EditorCommandTarget& context) = 0;

   /// @brief 直前の実行結果を取り消す
   /// @param context 操作対象のエディタシーン
   /// @return 元の状態を復元できた場合はtrue。失敗時は履歴上の位置を維持する。
   virtual bool Undo(EditorCommandTarget& context) = 0;

   /// @brief 操作でシーンファイルの内容が変わる場合はtrueを返す。
   virtual bool AffectsScene() const { return true; }

   /// @brief Undo/Redoメニューへ表示する操作名を取得する
   /// @return コマンドが所有する有効な文字列
   virtual const char* GetName() const = 0;
};

/// @brief 実行済み・取り消し済みコマンドを所有してUndo/Redo履歴を管理する
class EditorCommandStack {
public:
   /// @brief コマンドを実行し、成功時だけUndo履歴へ積む
   /// @param command 実行後に履歴が所有するコマンド
   /// @param context 操作対象のエディタシーン
   /// @return コマンドを適用できた場合はtrue
   bool Execute(std::unique_ptr<IEditorCommand> command, EditorCommandTarget& context);

   /// @brief 適用に成功済みのプレビュー操作を履歴に追加する。
   /// @param command 変更前後を保持するコマンド。
   void RecordApplied(std::unique_ptr<IEditorCommand> command);

   /// @brief 次のUndoがシーンファイルの内容を変更する場合はtrueを返す。
   bool UndoAffectsScene() const { return CanUndo() && undoStack_.back()->AffectsScene(); }

   /// @brief 次のRedoがシーンファイルの内容を変更する場合はtrueを返す。
   bool RedoAffectsScene() const { return CanRedo() && redoStack_.back()->AffectsScene(); }

   /// @brief 最新コマンドを取り消してRedo履歴へ移す
   /// @param context 操作対象のエディタシーン
   bool Undo(EditorCommandTarget& context);

   /// @brief 最新の取り消し済みコマンドを再実行する
   /// @param context 操作対象のエディタシーン
   bool Redo(EditorCommandTarget& context);

   /// @brief Undo/Redo両方の履歴を破棄する
   void Clear();

   /// @brief 取り消せるコマンドがあるか調べる
   /// @return Undo履歴が空でない場合はtrue
   bool CanUndo() const { return !undoStack_.empty(); }

   /// @brief 再実行できるコマンドがあるか調べる
   /// @return Redo履歴が空でない場合はtrue
   bool CanRedo() const { return !redoStack_.empty(); }

   /// @brief 次に取り消す操作名を取得する
   /// @return 操作名。履歴が空の場合は空文字列
   const char* GetUndoName() const;

   /// @brief 次に再実行する操作名を取得する
   /// @return 操作名。履歴が空の場合は空文字列
   const char* GetRedoName() const;

private:
   static constexpr size_t kMaxHistory = 128;              ///< 大きなスナップショットを保持する履歴の最大件数。
   std::deque<std::unique_ptr<IEditorCommand>> undoStack_; ///< 取り消し可能な編集コマンドを所有する履歴。
   /// @brief 取り消し後に再実行できる編集コマンドを所有する履歴。
   std::vector<std::unique_ptr<IEditorCommand>> redoStack_;
};

/// @brief 作成、Redo復元、選択、Undo削除を一つの生成経路にまとめる。
class CreateObjectCommand final : public IEditorCommand {
public:
   /// @brief 生成する具象型。パーティクルだけはObject継承外の所有経路を使う。
   enum class Kind {
      Empty,
      Model,
      Sprite,
      UIText,
      Skybox,
      Particle,
      UICanvas,
      UIButton,
      UISlider,
      UIToggle,
      UILabel,
      DirectionalLight,
      PointLight,
      SpotLight,
      AreaLight
   };

   /// @brief 初期配置と参照ID、親IDをまとめて一操作として保存する。
   CreateObjectCommand(
      Kind kind, Transform transform = Transform(), std::string assetId = {}, std::string parentId = {});

   /// @brief 初回は指定種別の要素を生成し、Redoでは保存状態と安定IDを復元する。
   /// @param context 現在の編集シーンへの操作窓口。
   /// @return 対象を生成または復元し、安定IDを取得できた場合はtrue。
   bool Execute(EditorCommandTarget& context) override;

   /// @brief 現在の状態をRedo用に保存してから、生成したObjectまたは粒子システムを削除する。
   /// @param context 実行時の対象を安定IDから解決できる編集シーンへの操作窓口。
   bool Undo(EditorCommandTarget& context) override;

   /// @brief Undo/Redoメニューへ表示する要素の生成の操作名を返す。
   /// @return コマンドの存続中有効な操作名。呼び出し側では解放しない。
   const char* GetName() const override;

private:
   Kind kind_;                    ///< 生成または処理する要素の種別。
   Transform initialTransform_{}; ///< 生成時に適用する位置・回転・拡縮。
   /// @brief assetId_: Resources配下のファイルを参照する永続アセットID。parentId_: 親オブジェクトの安定Entity ID。
   /// 空文字列はルート。objectId_: 編集や参照の対象オブジェクトを識別する安定Entity ID。
   std::string assetId_, parentId_, objectId_;
   nlohmann::json snapshot_; ///< Undo・再構築に使う対象の完全な保存状態。
};

/// @brief Inspectorで適用した一操作を安定IDと前後スナップショットで記録する。
class EditObjectStateCommand final : public IEditorCommand {
public:
   /// @brief 適用済み編集を取り込み、Undo/Redoでは既存実体へ復元する。
   EditObjectStateCommand(std::string id, nlohmann::json before, nlohmann::json after, bool particle, std::string name);

   /// @brief 適用済み編集を履歴へ取り込み、Redoでは編集後の保存状態を対象へ反映する。
   /// @param context 現在の編集シーンへの操作窓口。
   /// @return 変更前後が異なり、履歴登録または状態の適用に成功した場合はtrue。
   bool Execute(EditorCommandTarget& context) override;

   /// @brief 保存した編集前の状態を既存のObjectまたは粒子システムへ適用する。
   /// @param context 実行時の対象を安定IDから解決できる編集シーンへの操作窓口。
   bool Undo(EditorCommandTarget& context) override;

   /// @brief Undo/Redoメニューへ表示する状態編集の操作名を返す。
   /// @return コマンドの存続中有効な操作名。呼び出し側では解放しない。
   const char* GetName() const override { return name_.c_str(); }

private:
   bool Apply(EditorCommandTarget& context, const nlohmann::json& snapshot);
   std::string id_, name_; ///< id_: 同じ種類の要素を一意に識別するID。name_: 識別とエディター表示に使う名前。
   /// @brief before_: 取り消し時に戻す編集前の状態。after_: 再実行時に適用する編集後の状態。
   nlohmann::json before_, after_;
   bool particle_ = false;      ///< 編集対象が通常ObjectではなくParticleSystemかどうか。
   bool alreadyApplied_ = true; ///< 現在値へ反映済みで、履歴への登録だけが必要かどうか。
};

/// @brief 仮想カメラの追加・削除を同じ安定ID、保存状態、登録順で取り消す。
class VirtualCameraMembershipCommand final : public IEditorCommand {
public:
   /// @brief カメラの完全な保存状態と、実行時に追加するか削除するかを指定する。
   VirtualCameraMembershipCommand(nlohmann::json snapshot, bool create)
      : snapshot_(std::move(snapshot)), create_(create) {}

   /// @brief カメラの追加または削除を実行し、再実行時にも同じ安定IDを使う。
   bool Execute(EditorCommandTarget& context) override;

   /// @brief 作成したカメラを取り除くか、削除したカメラを元の位置へ復元する。
   bool Undo(EditorCommandTarget& context) override;

   /// @brief カメラの作成または削除を示す履歴の表示名を返す。
   const char* GetName() const override { return create_ ? "Create Virtual Camera" : "Delete Virtual Camera"; }

private:
   nlohmann::json snapshot_;                       ///< 復元時に使用する安定IDと設定、部品、参照先ID。
   std::optional<VirtualCameraPosition> position_; ///< 削除直前のワールドとBrainへの登録位置。
   bool create_;                                   ///< 実行時に追加し、取り消し時に削除する場合はtrue。
};

/// @brief 仮想カメラの適用済み編集を安定IDと前後スナップショットで記録する。
class EditVirtualCameraStateCommand final : public IEditorCommand {
public:
   /// @brief Inspectorまたはギズモで適用した一操作を記録する。
   /// @param id シーンが所有する仮想カメラの安定ID。DebugCameraの空IDは受け付けない。
   /// @param before 操作前の完全なカメラ保存状態。
   /// @param after 操作後の完全なカメラ保存状態。
   EditVirtualCameraStateCommand(std::string id, nlohmann::json before, nlohmann::json after);

   /// @brief 初回は適用済み編集を履歴へ取り込み、Redoでは変更後の状態を復元する。
   /// @param context 実行時のカメラを安定IDで解決する編集操作窓口。
   /// @return 対象と保存状態が有効で、履歴登録または復元に成功した場合はtrue。
   bool Execute(EditorCommandTarget& context) override;

   /// @brief 同じ安定IDの仮想カメラへ、部品構成を含む変更前の状態を復元する。
   /// @param context 現在の編集操作窓口。
   bool Undo(EditorCommandTarget& context) override;

   /// @brief Undo/Redoメニューへ表示するカメラ編集の操作名を返す。
   const char* GetName() const override { return "Edit Virtual Camera"; }

private:
   std::string id_;                ///< シーン内で名前変更に影響されないカメラID。
   nlohmann::json before_, after_; ///< 操作前後の完全なカメラ保存状態。
   bool alreadyApplied_ = true;    ///< 初回は復元せず、適用済み編集を履歴へ記録するか。
};

/// @brief 親とHierarchy順を同時に変更し、一回のUndoで戻す。
class ReorderObjectCommand final : public IEditorCommand {
public:
   /// @brief 対象の安定ID、親IDと表示順の前後を保存する。
   ReorderObjectCommand(std::string id, std::string beforeParent, std::string afterParent,
      std::vector<std::string> beforeOrder, std::vector<std::string> afterOrder);

   /// @brief 保存した変更後の親IDとHierarchy表示順を対象Objectへ適用する。
   /// @param context 現在の編集シーンへの操作窓口。
   /// @return 親または順序に変更があり、対象へ適用できた場合はtrue。
   bool Execute(EditorCommandTarget& context) override;

   /// @brief 対象Objectの親IDとHierarchy表示順を変更前へ戻す。
   /// @param context 実行時の対象を安定IDから解決できる編集シーンへの操作窓口。
   bool Undo(EditorCommandTarget& context) override;

   /// @brief Undo/Redoメニューへ表示する親子関係と表示順の変更の操作名を返す。
   /// @return コマンドの存続中有効な操作名。呼び出し側では解放しない。
   const char* GetName() const override { return "Reparent / Reorder Object"; }

private:
   bool Apply(EditorCommandTarget& context, const std::string& parent, const std::vector<std::string>& order);
   /// @brief id_: 同じ種類の要素を一意に識別するID。beforeParent_: 取り消し時に戻す親Entity ID。afterParent_:
   /// 再実行時に適用する親Entity ID。
   std::string id_, beforeParent_, afterParent_;
   /// @brief beforeOrder_: 取り消し時に復元するヒエラルキー表示順。afterOrder_:
   /// 再実行時に適用するヒエラルキー表示順。
   std::vector<std::string> beforeOrder_, afterOrder_;
};

/// @brief エディタ所有オブジェクトをスナップショット付きで削除するコマンド
class DeleteObjectCommand final : public IEditorCommand {
public:
   /// @brief オブジェクト削除コマンドを構築する
   /// @param objectId 削除対象のエディタオブジェクトID
   explicit DeleteObjectCommand(std::string objectId);

   /// @brief Objectの保存状態と子の参照を記録して削除し、選択状態も更新する。
   /// @param context 現在の編集シーンへの操作窓口。
   /// @return 削除対象が存在し、削除できた場合はtrue。
   bool Execute(EditorCommandTarget& context) override;

   /// @brief 削除前の保存状態からObjectを復元し、子の親参照と選択を戻す。
   /// @param context 実行時の対象を安定IDから解決できる編集シーンへの操作窓口。
   bool Undo(EditorCommandTarget& context) override;

   /// @brief Undo/Redoメニューへ表示するObjectの削除の操作名を返す。
   /// @return コマンドの存続中有効な操作名。呼び出し側では解放しない。
   const char* GetName() const override { return "Delete Object"; }

private:
   std::string objectId_;        ///< 編集や参照の対象オブジェクトを識別する安定Entity ID。
   RemovedEditorEntity removed_; ///< 削除前の状態と子参照・再生状態をまとめた復元情報。
};

/// @brief エディタ所有パーティクルをスナップショット付きで削除するコマンド
class DeleteParticleSystemCommand final : public IEditorCommand {
public:
   /// @brief パーティクル削除コマンドを構築する
   /// @param objectId 削除対象のエディタオブジェクトID
   explicit DeleteParticleSystemCommand(std::string objectId);

   /// @brief 粒子システムの保存状態と再生状態を記録して削除する。
   /// @param context 現在の編集シーンへの操作窓口。
   /// @return 削除対象が存在し、削除できた場合はtrue。
   bool Execute(EditorCommandTarget& context) override;

   /// @brief 保存状態から粒子システムを復元し、削除前の再生状態と選択を戻す。
   /// @param context 実行時の対象を安定IDから解決できる編集シーンへの操作窓口。
   bool Undo(EditorCommandTarget& context) override;

   /// @brief Undo/Redoメニューへ表示する粒子システムの削除の操作名を返す。
   /// @return コマンドの存続中有効な操作名。呼び出し側では解放しない。
   const char* GetName() const override { return "Delete Particle System"; }

private:
   std::string objectId_;        ///< 編集や参照の対象オブジェクトを識別する安定Entity ID。
   RemovedEditorEntity removed_; ///< 削除前の状態と子参照・再生状態をまとめた復元情報。
};

/// @brief オブジェクトの変形前後を保持してギズモ操作をUndo可能にするコマンド
class TransformObjectCommand final : public IEditorCommand {
public:
   /// @brief オブジェクト変形コマンドを構築する
   /// @param objectId 現在のシーン内の安定Entity ID
   /// @param before 操作前のトランスフォーム
   /// @param after 操作後のトランスフォーム
   TransformObjectCommand(std::string objectId, const Transform& before, const Transform& after);

   /// @brief 対象Objectのローカルトランスフォームへ操作後の姿勢を適用する。
   /// @param context 現在の編集シーンへの操作窓口。
   /// @return 対象のTransformComponentへ有限な姿勢を適用できた場合はtrue。
   bool Execute(EditorCommandTarget& context) override;

   /// @brief 対象Objectのローカルトランスフォームを操作前の姿勢へ戻す。
   /// @param context 実行時の対象を安定IDから解決できる編集シーンへの操作窓口。
   bool Undo(EditorCommandTarget& context) override;

   /// @brief Undo/Redoメニューへ表示するObjectの変形の操作名を返す。
   /// @return コマンドの存続中有効な操作名。呼び出し側では解放しない。
   const char* GetName() const override { return "Transform Object"; }

private:

   std::string objectId_; ///< 編集や参照の対象オブジェクトを識別する安定Entity ID。
   Transform before_{};   ///< 取り消し時に戻す編集前の状態。
   Transform after_{};    ///< 再実行時に適用する編集後の状態。
};

/// @brief パーティクルシステムの変形前後を保持してギズモ操作をUndo可能にするコマンド
class TransformParticleSystemCommand final : public IEditorCommand {
public:
   /// @brief パーティクル変形コマンドを構築する
   /// @param objectId Store IDまたはシーン所有パーティクルの安定キー
   /// @param before 操作前のトランスフォーム
   /// @param after 操作後のトランスフォーム
   TransformParticleSystemCommand(std::string objectId, const Transform& before, const Transform& after);

   /// @brief 対象粒子システムの放出形状へ操作後の姿勢を適用する。
   /// @param context 現在の編集シーンへの操作窓口。
   /// @return 対象粒子システムへ有限な放出姿勢を適用できた場合はtrue。
   bool Execute(EditorCommandTarget& context) override;

   /// @brief 対象粒子システムの放出形状を操作前の姿勢へ戻す。
   /// @param context 実行時の対象を安定IDから解決できる編集シーンへの操作窓口。
   bool Undo(EditorCommandTarget& context) override;

   /// @brief Undo/Redoメニューへ表示する粒子システムの変形の操作名を返す。
   /// @return コマンドの存続中有効な操作名。呼び出し側では解放しない。
   const char* GetName() const override { return "Transform Particle System"; }

private:

   std::string objectId_; ///< 編集や参照の対象オブジェクトを識別する安定Entity ID。
   Transform before_{};   ///< 取り消し時に戻す編集前の状態。
   Transform after_{};    ///< 再実行時に適用する編集後の状態。
};

/// @brief 任意オブジェクトのJSONスナップショットを復元する複製用コマンド
class RestoreObjectSnapshotCommand final : public IEditorCommand {
public:
   /// @brief スナップショット復元コマンドを構築する
   /// @param snapshot 復元するシリアライズ済みオブジェクト
   /// @param commandName Undo/Redoメニューへ表示する操作名
   RestoreObjectSnapshotCommand(nlohmann::json snapshot, std::string commandName);

   /// @brief 保存JSONからObjectまたは粒子システムを復元し、確定した安定IDを次回のRedo用に保持する。
   /// @param context 現在の編集シーンへの操作窓口。
   /// @return 保存JSONから対象を復元し、安定IDを取得できた場合はtrue。
   bool Execute(EditorCommandTarget& context) override;

   /// @brief 復元した対象の直前の状態を保存し、確定済みの安定IDで対象を削除する。
   /// @param context 実行時の対象を安定IDから解決できる編集シーンへの操作窓口。
   bool Undo(EditorCommandTarget& context) override;

   /// @brief Undo/Redoメニューへ表示するスナップショットの復元の操作名を返す。
   /// @return コマンドの存続中有効な操作名。呼び出し側では解放しない。
   const char* GetName() const override { return commandName_.c_str(); }

private:
   nlohmann::json snapshot_;      ///< Undo・再構築に使う対象の完全な保存状態。
   std::string restoredObjectId_; ///< 復元によって生成されたオブジェクトの安定ID。
   std::string commandName_;      ///< 履歴や操作表示に使う編集コマンド名。
};

/// @brief Component追加・削除と依存設定の復元を一操作として扱う。
class ModifyComponentCommand final : public IEditorCommand {
public:
   /// @brief 安定IDのObjectに対し、指定型を追加または削除する。
   /// @param objectId 現在のシーン内の安定Entity ID。
   /// @param typeName 登録されたComponent型名。
   /// @param add trueなら追加、falseなら削除。
   ModifyComponentCommand(std::string objectId, std::string typeName, bool add);

   /// @brief 操作前のObject全体を保存してから、指定型のコンポーネントを追加または削除する。
   /// @param context 現在の編集シーンへの操作窓口。
   /// @return 対象と型名が有効で、コンポーネントの追加または削除に成功した場合はtrue。
   bool Execute(EditorCommandTarget& context) override;

   /// @brief 保存したObject全体の状態を適用し、依存コンポーネントも含めて操作前へ戻す。
   /// @param context 実行時の対象を安定IDから解決できる編集シーンへの操作窓口。
   bool Undo(EditorCommandTarget& context) override;

   /// @brief Undo/Redoメニューへ表示するコンポーネントの追加・削除の操作名を返す。
   /// @return コマンドの存続中有効な操作名。呼び出し側では解放しない。
   const char* GetName() const override { return add_ ? "Add Component" : "Remove Component"; }

private:
   /// @brief objectId_: 編集や参照の対象オブジェクトを識別する安定Entity ID。typeName_:
   /// 対象コンポーネントをファクトリで識別する型名。
   std::string objectId_, typeName_;
   bool add_ = true;               ///< コンポーネントの追加ならtrue、削除ならfalse。
   nlohmann::json beforeSnapshot_; ///< 取り消しで復元する操作前の完全な保存状態。
};

/// @brief コマンド実行中だけ渡す編集操作。所有ストアやContextの内部状態を公開しない。
class EditorCommandTarget {
public:
   /// @brief 派生するシーン操作窓口を安全に破棄する。
   virtual ~EditorCommandTarget() = default;

   /// @brief 現在のシーンで編集可能なIDか調べる。
   virtual bool Contains(const std::string& id, bool particle) const = 0;

   /// @brief 指定IDの共有設定に検証済みの値を反映する。
   /// @param id 変更先のアセットID。
   /// @param data 復元する設定JSON。
   /// @return アセットに反映できた場合はtrue。
   virtual bool ApplyParameterAsset(const std::string& id, const nlohmann::json& data) = 0;

   /// @brief 現在の状態を安定ID付きで取得する。
   virtual nlohmann::json Capture(const std::string& id, bool particle) = 0;

   /// @brief 作成またはRedo復元を行い、選択と復元可能なスナップショットを確定する。
   virtual nlohmann::json Create(CreateObjectCommand::Kind kind, const Transform& pose, const std::string& assetId,
      const std::string& parentId, const nlohmann::json& snapshot) = 0;

   /// @brief 削除に必要な階層・選択・非表示状態をまとめて更新する。
   virtual bool Remove(const std::string& id, bool particle, RemovedEditorEntity& removed) = 0;

   /// @brief 削除直前の所有区分・階層・再生状態を復元して選択する。
   virtual bool Restore(const RemovedEditorEntity& removed, bool particle) = 0;

   /// @brief 既存対象へ保存状態を適用する。
   virtual bool ApplySnapshot(const std::string& id, const nlohmann::json& snapshot, bool particle) = 0;

   /// @brief 保存状態のカメラを追加または削除し、削除時の登録位置を以後の復元用に記録する。
   virtual bool SetCameraPresent(
      const nlohmann::json& snapshot, bool present, std::optional<VirtualCameraPosition>& position) = 0;

   /// @brief シーンが指定IDの仮想カメラを所有しているか調べる。DebugCameraは対象外とする。
   virtual bool ContainsCamera(const std::string& id) const = 0;

   /// @brief 既存の仮想カメラへ完全な保存状態を適用し、部品を参照するゲーム側を再接続する。
   virtual bool ApplyCameraSnapshot(const std::string& id, const nlohmann::json& snapshot) = 0;

   /// @brief 有限な姿勢を対象の所有者に一括適用する。
   virtual bool ApplyPose(const std::string& id, const Transform& pose, bool particle) = 0;

   /// @brief 親とHierarchy順を一緒に変更する。
   virtual bool Reorder(const std::string& id, const std::string& parent, const std::vector<std::string>& order) = 0;

   /// @brief スナップショットから作成し、確定したIDを返すデータに反映する。
   virtual nlohmann::json RestoreSnapshot(const nlohmann::json& snapshot) = 0;

   /// @brief UI画面全体を一操作で配置・復元・削除する。成功時は確定ID付き保存状態を返す。
   virtual nlohmann::json ApplyUIScreen(const nlohmann::json& asset, bool remove, bool freshIds) = 0;

   /// @brief コンポーネントを型名で追加・削除する。
   virtual bool ModifyComponent(const std::string& id, const std::string& typeName, bool add) = 0;
};

} // namespace GameEngine

#endif
