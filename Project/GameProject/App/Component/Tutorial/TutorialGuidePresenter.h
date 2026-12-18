#pragma once

#include "GameProject/App/Component/UI/UIFrameFlow.h"
#include "GameProject/App/Component/Vehicle/VehicleInputComponent.h"
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>

namespace GameEngine {
class Object;
struct SceneDrawContext;
class SceneWorld;
class Sprite;
class UITextComponent;
}

namespace App {
enum class LandingResult;

/// @brief チュートリアルの案内表示に必要な安定ID。
struct TutorialGuideIds {
   std::string headingObjectId = "UIText:TutorialHeading";               ///< 練習する動作の見出し。
   std::string feedbackObjectId = "UIText:TutorialFeedback";             ///< 操作結果を即座に表示するUI。
   std::string promptObjectId = "UIText:TutorialPrompt";                 ///< 操作の入力一覧。
   std::string nextPromptObjectId = "UIText:TutorialNextPrompt";         ///< 説明を進める長押し案内。
   std::string nextMeterTrackObjectId = "Sprite:TutorialNextMeterTrack"; ///< 長押しメーターの全体。
   std::string nextMeterFillObjectId = "Sprite:TutorialNextMeterFill";   ///< 長押しメーターの進捗部分。
   std::string backdropObjectId = "Sprite:TutorialBackdrop";             ///< 案内全体の背景。
   /// @brief 背景の外枠を上から時計回りに参照する。
   std::array<std::string, kFrameFlowSides.size()> backdropFrameObjectIds{"Sprite:TutorialBackdropFrameTop",
      "Sprite:TutorialBackdropFrameRight", "Sprite:TutorialBackdropFrameBottom", "Sprite:TutorialBackdropFrameLeft"};
};
/// @brief チュートリアルで進行・表示に共有する課題の識別子。
enum class TutorialPhase {
   DrivingIntro,
   DriftIntro,
   DriftPractice,
   JumpIntro,
   JumpPractice,
   AirControlIntro,
   AirControlPractice,
   GoalGuidanceIntro,
   PlanetTransfer,
   Goal,
   Complete,
};

/// @brief 進行側が確定した表示用スナップショット。コンポーネント参照を持たない。
struct TutorialGuideState {
   TutorialPhase phase = TutorialPhase::DrivingIntro; ///< 現在の課題。
   bool transitionFailed = false;                     ///< クリア後のシーン切替が失敗し再試行を待っているか。
   float nextHoldProgress = 0.0f;                   ///< 「次へ」の長押し進捗（0から1）。
   VehicleControlLabels controls;                     ///< 接続状態と現在の割り当てを反映した入力名。
   std::int32_t miniTurboCount = 0;                   ///< 達成回数。
   std::int32_t requiredMiniTurbos = 0;               ///< 課題の達成に必要な回数。
   bool canFireMiniTurbo = false;                     ///< ターボ発動可能か。
   bool isDrifting = false;                           ///< ドリフト中か。
   bool isAirborne = false;                           ///< 空中か。
   bool aligned = false;                              ///< 機体の底が地表と平行か。
   bool airRotationPerformed = false;                 ///< 空中回転の練習を達成したか。
};

/// @brief 左上にまとめて表示する案内のシーン参照。
struct TutorialGuideView {
   /// @brief テキストと背景を同じワールドから解決し直す。
   void Bind(GameEngine::SceneWorld& world, const TutorialGuideIds& ids, GameEngine::UITextComponent* text);
   /// @brief 案内の各要素に表示と配置に必要な部品が揃っているか確認する。
   bool IsReady() const;
   static constexpr std::size_t kTextCount = 5;     ///< 配置とフェードを同期するテキスト要素の数。
   static constexpr std::size_t kSpriteCount = 3 + kFrameFlowSides.size(); ///< 背景、メーター、枠を構成する数。
   GameEngine::UITextComponent* heading = nullptr;  ///< 練習する動作の見出し。
   GameEngine::UITextComponent* body = nullptr;     ///< 練習の説明文。
   GameEngine::UITextComponent* prompts = nullptr;  ///< 練習する操作の案内。
   GameEngine::UITextComponent* nextPrompt = nullptr; ///< 説明を進める長押し案内。
   GameEngine::UITextComponent* feedback = nullptr; ///< 達成状況と操作結果。
   GameEngine::Sprite* backdrop = nullptr;         ///< 全段を収める背景。
   GameEngine::Sprite* nextMeterTrack = nullptr;   ///< 長押しメーターの全体。
   GameEngine::Sprite* nextMeterFill = nullptr;    ///< 長押しメーターの進捗部分。
   std::array<GameEngine::Sprite*, kFrameFlowSides.size()> backdropFrames{}; ///< 上から時計回りの枠の各辺。

   /// @brief 案内テキストを上から並べる順に返す。
   std::array<GameEngine::UITextComponent*, kTextCount> TextElements() const {
      return {heading, body, prompts, feedback, nextPrompt};
   }

   /// @brief 案内のフェードを同期する背景・メーター・枠のスプライトを返す。
   std::array<GameEngine::Sprite*, kSpriteCount> SpriteElements() const;
};

/// @brief 案内・結果文面とフェードを管理し、課題の進行判定から分離する。
class TutorialGuidePresenter {
public:
   /// @brief 案内履歴を消し、シーンに設定された文字と背景の不透明度を保存する。
   void Reset(const TutorialGuideView& view);

   /// @brief 説明の切り替えが終わり、次へ進む入力を受け付けられるかを返す。
   bool IsReady() const { return guideFadeState_ == GuideFadeState::Visible; }

   /// @brief 課題・入力割り当て・操作結果を反映し、案内全体の配置とフェードを同期する。
   /// @param state 現在の課題と入力・車両状態。
   /// @param view 解決済みの案内表示先。
   /// @param deltaTime 前回更新からの時間（秒）。
   /// @param fadeDuration フェード片道にかかる時間（秒）。
   void Update(const TutorialGuideState& state, const TutorialGuideView& view, float deltaTime, float fadeDuration);

   /// @brief 車体と案内の重なりによる半透明化を、課題切り替えのフェードに重ねる。
   /// @param view 配置が確定した案内の表示先。
   /// @param player 車体の描画モデルを持つプレイヤー。
   /// @param context 描画に使うカメラとUIの表示範囲。
   void ApplyGuideOpacity(
      const TutorialGuideView& view, const GameEngine::Object& player, const GameEngine::SceneDrawContext& context);

   /// @brief ドリフト終了の成否を一定時間表示する。
   void ShowDriftResult(bool fired);
   /// @brief 着地品質に対応する結果文面を更新する。
   void ShowLandingResult(LandingResult result);
   /// @brief 元の惑星に戻った際の再挑戦案内を追加する。
   void ShowReturnToSource();

   /// @brief 前の着地結果を消去する。
   void ClearLandingFeedback() { landingFeedback_.clear(); }

private:
   using Phase = TutorialPhase;
   enum class GuideFadeState {
      Visible,
      FadingOut,
      FadingIn,
   };

   struct GuideText {
      std::string heading;
      std::string body;
      GameEngine::InputPrompt prompts;
      bool showNext = false;
   };

   GuideText BuildGuideText(const TutorialGuideState& state) const;
   static void UpdateLayout(const TutorialGuideView& view);
   static void UpdateNextMeter(const TutorialGuideView& view, float progress);
   void UpdateBackdropFrame(const TutorialGuideView& view, float deltaTime);
   void UpdateFeedback(const TutorialGuideState& state, GameEngine::UITextComponent& feedbackText);

   GuideFadeState guideFadeState_ = GuideFadeState::Visible; ///< 案内文のフェード状態。
   std::optional<Phase> displayedPhase_;                     ///< 現在画面に適用されている課題。
   bool displayedAirborne_ = false;                         ///< 表示中の操作案内が参照する空中状態。
   std::string landingFeedback_;                             ///< 着地の結果に対応する説明。
   std::string driftFeedback_;                               ///< 直近のドリフト結果。
   float driftFeedbackRemaining_ = 0.0f;                     ///< 操作結果を表示する残り時間。進行判定には使わない。
   std::array<float, TutorialGuideView::kTextCount> textBaseOpacities_{}; ///< 上から順に並べた各段の基準不透明度。
   std::array<float, TutorialGuideView::kSpriteCount> spriteBaseOpacities_{}; ///< 背景・メーター・枠の基準不透明度。
   float guideVisibility_ = 1.0f;                            ///< フェードによる表示割合。
   float overlapOpacity_ = 1.0f;                            ///< 車体と重なる間だけ下げる不透明度の倍率。
   float frameFlowOffset_ = 0.0f;                           ///< 四辺が共有する正規化UVの移動量。
};
}
