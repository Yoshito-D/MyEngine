#pragma once

#ifdef USE_IMGUI
#include <d3d12.h>
#include <Windows.h>
#include "imgui.h"
#include "imgui_impl_dx12.h"
#include "imgui_impl_win32.h"
#include "GameEngine/Editor/ImGui/ImGuiHelper.h"
#include "GameEngine/Utility/Logger.h"
#include <cstdint>
#include <functional>
#include <map>
#include <vector>

namespace GameEngine {
class GraphicsDevice;
class OffscreenRenderTarget;

/// @brief ImGuiマネージャークラス
class ImGuiManager {
public:
   /// @brief 初期化
   /// @param hwnd ウィンドウハンドル
   /// @param device グラフィックスデバイス
   void Initialize(HWND hwnd, GraphicsDevice* device);

   /// @brief 開始時の処理
   void BeginFrame();

   /// @brief 終了時の処理（メインウィンドウへの描画のみ）
   /// @param commandList コマンドリスト
   void EndFrame(ID3D12GraphicsCommandList* commandList);

   /// @brief マルチビューポートのサブウィンドウをPresent（PostDraw後に呼ぶこと）
   void PresentPlatformWindows();

   /// @brief 終了処理
   void Finalize();

   /// @brief DockSpaceを表示
   void ShowDockSpace();

   /// @brief 上部メニューバーに共通のウィンドウ表示メニューを描画する。
   /// @param menuCallback ファイルなどの追加メニューを描画する処理。
   void ShowMainMenuBar(const std::function<void()>& menuCallback = {});

   /// @brief ウィンドウメニューと閉じるボタンで共有する表示状態を取得する。
   /// @param stableId 言語やシーンが変わっても同じウィンドウを識別するID。
   /// @param label メニューに表示する日本語・英語のラベル（文字列リテラル）。
   /// @param defaultVisible 初回登録時の表示状態。
   /// @return 初回だけ既定値を登録し、現在の表示状態を値で返す。
   bool GetEditorWindowVisibility(const char* stableId, ImGuiHelper::LocalizedText label, bool defaultVisible = true);

   /// @brief 登録済みウィンドウの表示状態を設定する。
   /// @param stableId GetEditorWindowVisibilityで登録した固定ID。
   /// @param visible 表示する場合はtrue。
   /// @return IDが未登録の場合はfalse。未登録ウィンドウは追加しない。
   bool SetEditorWindowVisibility(const char* stableId, bool visible);

   /// @brief ビューポートを表示
   /// @param renderTarget オフスクリーンレンダーターゲット
   /// @param isSceneHovered シーンがホバーされているかの出力
   /// @param overlayCallback Sceneの画像上に描画する編集操作
   /// @param gameView trueなら編集操作なしのGameタブとして共有レンダー結果を表示する
   void ShowViewport(OffscreenRenderTarget* renderTarget, bool& isSceneHovered,
      const std::function<void(float, float, float, float)>& overlayCallback = {}, bool gameView = false);

   /// @brief エンジン設定ウィンドウを表示
   /// @param isDockSpaceVisible ドッキングスペース表示フラグの参照
   void ShowEngineSettings(bool& isDockSpaceVisible);

   /// @brief エンジン・ゲーム・エディターの最近のログを表示し、条件による絞り込みを受け付ける。
   void ShowLogWindow();

   /// @brief ドッキングスペースが表示されているかを取得
   /// @return ドッキングスペース表示状態
   bool IsDockSpaceVisible() const { return isDockSpaceVisible_; }

   /// @brief マルチビューポートが有効かを取得
   /// @return マルチビューポート有効状態
   bool IsMultiViewportEnabled() const { return multiViewportEnabled_; }

   /// @brief マルチビューポートの有効状態を設定
   /// @param enabled 有効状態
   void SetMultiViewportEnabled(bool enabled) { multiViewportEnabled_ = enabled; }

   /// @brief エディター表示言語を取得
   /// @return エディター表示言語
   ImGuiHelper::EditorLanguage GetLanguage() const { return language_; }

   /// @brief エディター表示言語を設定
   /// @param language エディター表示言語
   void SetLanguage(ImGuiHelper::EditorLanguage language);

private:
   struct EditorWindowState {
      ImGuiHelper::LocalizedText label; ///< メニューへ表示するウィンドウ名の日本語・英語ラベル。
      bool visible;                     ///< Objectを描画対象として表示するか。
   };

   std::map<std::string, EditorWindowState> editorWindows_; ///< 登録名に対応するエディターウィンドウの表示状態。
   std::vector<Logger::LogEntry> logEntries_; ///< 描画時にログ出力側をロックしないための履歴のコピー。
   std::uint64_t logHistoryRevision_ = 0;     ///< 最後に取得したログ履歴の更新番号。
   ImGuiTextFilter logTextFilter_;           ///< ログ本文や出力元に適用する文字列フィルター。
   std::int32_t logLevelFilter_ = 0;         ///< レベル選択。0はすべてのレベルを表示する。
   std::int32_t logChannelFilter_ = 0;       ///< チャンネル選択。0はすべてのチャンネルを表示する。
   bool logAutoScroll_ = true;               ///< 末尾を表示中に新着ログへ追従するか。
   bool isDockSpaceVisible_ = true;   // ドッキングスペース表示フラグ
   bool multiViewportEnabled_ = true; // マルチビューポート有効フラグ
   bool resetLayoutRequested_ = false; ///< 次のフレームでドッキング配置を初期化する要求。
   HWND windowHandle_ = nullptr; // Windowが所有する非所有ハンドル
   ImGuiStyle unscaledStyle_;    ///< DPI倍率を掛ける前の基準スタイル。
   float uiScale_ = 1.0f;        ///< エディターUIの基準サイズへ掛ける倍率。
   ImGuiHelper::EditorLanguage language_ = ImGuiHelper::EditorLanguage::Japanese; ///< エディター表示言語。
};
}
#endif
