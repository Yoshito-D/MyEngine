#pragma once

#include "GameEngine/Object/Component/Base/IObjectComponent.h"
#include "GameEngine/Object/Object.h"
#include "GameEngine/Object/ObjectType.h"
#include <algorithm>
#include <functional>
#include <string>
#include <unordered_map>
#include <vector>

namespace GameEngine {
class Object;

/// @brief オブジェクトのコンポーネント生成関数と型制約をまとめる。
class ComponentRegistry {
public:
   /// @brief 接続先を受け取り、生成したコンポーネントを返す関数。
   using Factory = std::function<IObjectComponent*(Object&)>;

   /// @brief エンジンとアプリの登録を明示的に実行し、検証済みの表を公開する。
   static void Initialize(void (*registerComponents)(ComponentRegistry&));

   /// @brief 起動時の登録が完了した型情報を読み取り専用で参照する。
   static const ComponentRegistry& GetInstance();

   /// @brief 標準の追加処理を使う型名、表示名、接続可能種別を一括登録する。
   template <typename T> void Register(ObjectTypeMask supportedObjectTypes = kAllObjectTypes) {
      // 各コンポーネントが公開する型名・表示名を共通のファクトリー形式へ束ねる。
      RegisterFactory(
         T::kTypeName, [](Object& object) -> IObjectComponent* { return object.AddComponent<T>(); }, T::kDisplayName,
         supportedObjectTypes);
   }

   /// @brief 型名を登録する。不正または重複する型名を拒否し、起動時の検証に記録する。
   bool RegisterFactory(const std::string& typeName, Factory factory, ComponentDisplayName displayName = {},
      ObjectTypeMask supportedObjectTypes = kAllObjectTypes);

   /// @brief 起動時の登録エラーを一括で報告し、起動を中断する。
   void ValidateRegistrations() const;

   /// @brief 登録された型を所有者へ追加する。非対応の型なら nullptr を返す。
   IObjectComponent* CreateComponent(Object& owner, const std::string& typeName) const;

   /// @brief 実体を生成せず、登録型と適用可能なObject種別を検証する。
   bool Supports(const std::string& typeName, ObjectType type) const;

   /// @brief 指定の型名に生成関数があるかを返す。
   bool HasFactory(const std::string& typeName) const;

   /// @brief 全登録型の名前をソートして返す。
   std::vector<std::string> GetRegisteredTypeNames() const;

   /// @brief 指定オブジェクトへ追加できる登録済みコンポーネント型を取得する
   /// @param owner 追加先オブジェクト
   /// @return 対応しているコンポーネント型名の一覧
   std::vector<std::string> GetRegisteredTypeNames(const Object& owner) const;

#ifdef USE_IMGUI
   /// @brief 表示言語に応じた登録名を返す。未登録の場合は型名を返す。
   std::string GetDisplayName(const std::string& typeName) const;
#endif

private:
   void RegisterEngineComponents();
   static ComponentRegistry registry_;
   struct Registration {
      Factory factory; ///< 所有オブジェクトに具象コンポーネントを追加する生成処理。
      /// @brief このコンポーネントを接続できるObject種別のビット集合。
      ObjectTypeMask supportedObjectTypes = kAllObjectTypes;
   };

   /// @brief コンポーネント型名ごとの生成処理と接続可能種別。
   std::unordered_map<std::string, Registration> registrations_;
   std::vector<std::string> registrationErrors_; ///< 起動時に検出した登録エラー。
#ifdef USE_IMGUI
   std::unordered_map<std::string, ComponentDisplayName> displayNames_; ///< 登録型名ごとの日本語・英語の表示名。
#endif
};
}
