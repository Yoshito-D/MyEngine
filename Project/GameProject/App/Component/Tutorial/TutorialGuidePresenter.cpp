#include "GameProject/App/Component/Tutorial/TutorialGuidePresenter.h"
#include "GameProject/App/Component/Vehicle/VehicleLandingBoost.h"
#include "GameEngine/Object/Component/UI/UIAnimationTypes.h"
#include "GameEngine/Object/Component/UI/UITextComponent.h"
#include "GameEngine/Framework/EngineContext.h"
#include "GameEngine/Object/Component/Base/TransformComponent.h"
#include "GameEngine/Object/Component/Rendering/MaterialComponent.h"
#include "GameEngine/Object/Component/Rendering/RenderComponent.h"
#include "GameEngine/Object/Object.h"
#include "GameEngine/Object/Sprite/Sprite.h"
#include <algorithm>
#include <utility>

namespace App {
namespace {
constexpr float kTextGapPixels = 16.0f;
constexpr float kNextMeterGapPixels = 6.0f;
constexpr float kBackdropPaddingPixels = 24.0f;
constexpr float kBackdropBorderPixels = 2.0f;
}

std::array<GameEngine::Sprite*, TutorialGuideView::kSpriteCount> TutorialGuideView::SpriteElements() const {
   std::array<GameEngine::Sprite*, kSpriteCount> elements{backdrop, nextMeterTrack, nextMeterFill};
   std::ranges::copy(backdropFrames, elements.end() - backdropFrames.size());
   return elements;
}

void TutorialGuidePresenter::Reset(const TutorialGuideView& view) {
   *this = {};
   const auto elements = view.TextElements();

   for (size_t index = 0; index < elements.size(); ++index) {
      textBaseOpacities_[index] = elements[index]->GetStyle().color.w;
   }

   const auto spriteElements = view.SpriteElements();

   for (size_t index = 0; index < spriteElements.size(); ++index) {
      const auto* material = spriteElements[index]->GetComponent<GameEngine::MaterialComponent>()->GetMaterial();
      spriteBaseOpacities_[index] = material->GetColor().w;
   }
}

void TutorialGuidePresenter::Update(
   const TutorialGuideState& state, const TutorialGuideView& view, float deltaTime, float fadeDuration) {
   if (!displayedPhase_) {
      // 初回はフェードを待たず、読み込み直後から案内を読める状態にする。
      displayedPhase_ = state.phase;
   }

   if (*displayedPhase_ != state.phase) {
      guideFadeState_ = GuideFadeState::FadingOut;
   } else if (guideFadeState_ == GuideFadeState::FadingOut) {
      // フェード中に課題が戻ったときは、現在の透明度から復帰する。
      guideFadeState_ = GuideFadeState::FadingIn;
   }

   const float visibilityStep = std::max(deltaTime, 0.0f) / std::max(fadeDuration, 0.0001f);

   if (guideFadeState_ == GuideFadeState::FadingOut) {
      guideVisibility_ = std::max(guideVisibility_ - visibilityStep, 0.0f);

      if (guideVisibility_ <= 0.0f) {
         // 文面の差し替えを完全透明時に限定し、異なる案内が途中で瞬間的に切り替わるのを隠す。
         displayedPhase_ = state.phase;
         guideFadeState_ = GuideFadeState::FadingIn;
      }
   } else if (guideFadeState_ == GuideFadeState::FadingIn) {
      guideVisibility_ = std::min(guideVisibility_ + visibilityStep, 1.0f);

      if (guideVisibility_ >= 1.0f) {
         guideFadeState_ = GuideFadeState::Visible;
      }
   }

   driftFeedbackRemaining_ = std::max(0.0f, driftFeedbackRemaining_ - std::max(deltaTime, 0.0f));

   // 課題が切り替わったフレームでも、フェード中の「次へ」に決定入力の反転を表示する。
   auto guide = BuildGuideText(state, *displayedPhase_);
   view.heading->SetText(std::move(guide.heading));
   view.body->SetText(std::move(guide.body));

   view.prompts->SetInputPrompt(std::move(guide.prompts));
   view.nextPrompt->SetInputPrompt(
      guide.showNext ? GameEngine::FormatInputPrompt(state.controls.confirm, "長押しで次へ") : GameEngine::InputPrompt{});

   // 満了したメーターは、その説明が消えるまで満タンのまま残す。
   UpdateNextMeter(view, *displayedPhase_ == state.phase ? state.nextHoldProgress : 1.0f);

   if (*displayedPhase_ == state.phase) {
      // 次の課題の補足文が古い本文の下へ先に現れないよう、他の段と同じ時点で切り替える。
      UpdateFeedback(state, *view.feedback);
   }

   UpdateLayout(view);
   UpdateBackdropFrame(view, deltaTime);
   ApplyGuideOpacity(view);
}

void TutorialGuidePresenter::UpdateLayout(const TutorialGuideView& view) {
   const auto* headingTransform = view.heading->GetOwner().GetComponent<GameEngine::TransformComponent>();
   const auto origin = headingTransform->GetLocalPose().translation;
   float nextY = origin.y;
   float width = 0.0f;

   // 固定座標では長い説明の折り返しで重なるため、描画と同じ計測結果から次の表示位置を決める。
   for (auto* text : view.TextElements()) {
      if (text->GetText().empty()) {
         continue;
      }

      auto* transform = text->GetOwner().GetComponent<GameEngine::TransformComponent>();
      auto pose = transform->GetLocalPose();

      if (pose.translation.x != origin.x || pose.translation.y != nextY) {
         pose.translation.x = origin.x;
         pose.translation.y = nextY;
         transform->ApplyLocalPose(pose);
      }

      const auto size = GameEngine::EngineContext::MeasureText(text->GetText(), text->GetStyle());
      width = std::max(width, size.x);
      nextY += size.y + kTextGapPixels;
   }

   if (!view.nextPrompt->GetText().empty()) {
      const float meterY = nextY - kTextGapPixels + kNextMeterGapPixels;
      const GameEngine::Vector2 meterPosition{origin.x, -meterY};
      view.nextMeterTrack->SetPosition(meterPosition);
      view.nextMeterFill->SetPosition(meterPosition);
      nextY = meterY + view.nextMeterTrack->GetSize().y + kTextGapPixels;
   }

   // テキストは上端から下向き、Spriteは上端から上向きに数えるのでYだけ変換する。
   const GameEngine::Vector2 backdropPosition{origin.x - kBackdropPaddingPixels, kBackdropPaddingPixels - origin.y};
   const GameEngine::Vector2 backdropSize{
      width + kBackdropPaddingPixels * 2.0f, nextY - origin.y - kTextGapPixels + kBackdropPaddingPixels * 2.0f};
   const auto currentSize = view.backdrop->GetSize();

   if (currentSize.x != backdropSize.x || currentSize.y != backdropSize.y) {
      view.backdrop->SetSize(backdropSize);
   }

   view.backdrop->SetPosition(backdropPosition);
}

void TutorialGuidePresenter::UpdateNextMeter(const TutorialGuideView& view, float progress) {
   const auto setVisible = [](GameEngine::Sprite& sprite, bool visible) {
      auto* render = sprite.GetComponent<GameEngine::RenderComponent>();
      auto settings = render->DescribeSettings();

      if (settings.visible != visible) {
         settings.visible = visible;
         render->Configure(settings);
      }
   };

   const bool display = !view.nextPrompt->GetText().empty();
   setVisible(*view.nextMeterTrack, display);
   setVisible(*view.nextMeterFill, display && progress > 0.0f);

   // 左端を原点にして塗りだけを伸ばす。進捗のたびにQuadを作り直す必要はない。
   if (display && progress > 0.0f && progress != view.nextMeterFill->GetScale().x) {
      view.nextMeterFill->SetScale({progress, 1.0f});
   }
}

void TutorialGuidePresenter::UpdateBackdropFrame(const TutorialGuideView& view, float deltaTime) {
   using GameEngine::Matrix4x4;
   using GameEngine::Vector2;
   const auto size = view.backdrop->GetSize();
   const float border = kBackdropBorderPixels;
   const float frameWidth = size.x + 2.0f * border;
   const float perimeter = 2.0f * (frameWidth + size.y);
   const float horizontal = frameWidth / perimeter;
   const float vertical = size.y / perimeter;
   frameFlowOffset_ = AdvanceFrameFlow(frameFlowOffset_, deltaTime);
   const float phase = frameFlowOffset_;

   // ポーズと同じ帯画像を使う。下辺と左辺のUを反転し、角で隣の辺と位相をそろえる。
   const std::array uvs{
      Matrix4x4{{{horizontal, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 1, 0}, {phase, 0, 0, 1}}},
      Matrix4x4{{{0, -1, 0, 0}, {vertical, 0, 0, 0}, {0, 0, 1, 0}, {phase + horizontal, 1, 0, 1}}},
      Matrix4x4{{{-horizontal, 0, 0, 0}, {0, -1, 0, 0}, {0, 0, 1, 0}, {phase + 2 * horizontal + vertical, 1, 0, 1}}},
      Matrix4x4{{{0, 1, 0, 0}, {-vertical, 0, 0, 0}, {0, 0, 1, 0}, {phase + 1, 0, 0, 1}}}};
   const std::array positions{Vector2{-border, border}, Vector2{size.x, 0.0f},
      Vector2{-border, -size.y}, Vector2{-border, 0.0f}};
   const std::array sizes{Vector2{frameWidth, border}, Vector2{border, size.y},
      Vector2{frameWidth, border}, Vector2{border, size.y}};

   for (size_t side = 0; side < view.backdropFrames.size(); ++side) {
      auto* sprite = view.backdropFrames[side];
      auto* transform = sprite->GetComponent<GameEngine::TransformComponent>();
      auto pose = transform->GetLocalPose();
      const auto& position = positions[side];
      const auto currentSize = sprite->GetSize();

      if (pose.translation.x != position.x || pose.translation.y != position.y) {
         pose.translation.x = position.x;
         pose.translation.y = position.y;
         transform->ApplyLocalPose(pose);
      }

      if (currentSize.x != sizes[side].x || currentSize.y != sizes[side].y) {
         sprite->SetSize(sizes[side]);
      }

      sprite->GetComponent<GameEngine::MaterialComponent>()->EditMaterial()->SetUVTransform(uvs[side]);
   }
}

void TutorialGuidePresenter::ApplyGuideOpacity(const TutorialGuideView& view) const {
   const float easedVisibility =
      GameEngine::EvaluateUIEasing(guideVisibility_, GameEngine::UIEasingType::EaseInOutSine);

   // シーン側で調整された基準アルファを保ったまま、遷移分の係数だけを掛ける。
   const auto elements = view.TextElements();

   for (size_t index = 0; index < elements.size(); ++index) {
      elements[index]->SetOpacity(textBaseOpacities_[index] * easedVisibility);
   }

   const auto spriteElements = view.SpriteElements();

   for (size_t index = 0; index < spriteElements.size(); ++index) {
      auto* material = spriteElements[index]->GetComponent<GameEngine::MaterialComponent>()->EditMaterial();
      auto color = material->GetColor();
      const float opacity = spriteBaseOpacities_[index] * easedVisibility;

      if (color.w != opacity) {
         color.w = opacity;
         material->SetColor(color);
      }
   }
}

void TutorialGuidePresenter::ShowLandingResult(LandingResult result) {
   switch (result) {
      case LandingResult::Success:
         landingFeedback_ = "着地成功！　地表に姿勢を合わせて、速度を維持できました。";
         break;
      case LandingResult::Normal:
         landingFeedback_ = "着地できました。車体の底を地表と平行にすると、よりきれいに着地できます。";
         break;
      case LandingResult::Failure:
         landingFeedback_ = "車体が傾いていたため減速しました。空中で姿勢を整えて着地しましょう。";
         break;
   }
}

void TutorialGuidePresenter::UpdateFeedback(
   const TutorialGuideState& state, GameEngine::UITextComponent& feedbackText) {
   std::string feedback;

   if (state.phase == Phase::DriftPractice) {
      if (state.canFireMiniTurbo) {
         feedback = state.controls.usesDriftButton ? "ターボ準備OK！　ドリフト操作を離すと発動！"
                                                  : "ターボ準備OK！　旋回入力を戻すと発動！";
      } else if (state.isDrifting) {
         feedback = state.controls.usesDriftButton ? "ドリフト中…　操作を押し続けてターボをためましょう。"
                                                  : "ドリフト中…　同じ方向へ曲がり続けてターボをためましょう。";
      } else if (driftFeedbackRemaining_ > 0.0f) {
         feedback = driftFeedback_;
      } else {
         feedback = state.controls.usesDriftButton ? "ドリフト操作を押しながら曲がりましょう。"
                                                  : "同じ方向へ曲がり続けると、ドリフトが始まります。";
      }
      feedback = "ミニターボ　" + std::to_string(state.miniTurboCount) + " / " +
         std::to_string(state.requiredMiniTurbos) + "\n" + feedback;
   } else if (state.phase == Phase::JumpPractice) {
      feedback = state.isAirborne ? "ジャンプ中！　この惑星に着地してみましょう。" : "ジャンプ 0 / 1";
   } else if (state.phase == Phase::AirControlIntro) {
      feedback = landingFeedback_;
   } else if (state.phase == Phase::AirControlPractice) {
      if (state.airRotationPerformed) {
         feedback = "姿勢を整えて、最初の惑星へ着地しましょう。";
      } else if (state.isAirborne) {
         feedback = "ピッチやロールの操作で、機体を回転させましょう。";
      } else {
         feedback = "空中回転 0 / 1　ジャンプして、空中で機体を傾けてみましょう。";
      }
   } else if (state.phase == Phase::PlanetTransfer || state.phase == Phase::Goal) {
      if (state.isAirborne) {
         if (state.aligned) {
            feedback = "姿勢OK！　車体の底と地表を平行に保ちましょう。";
         } else {
            feedback = "ピッチやロールの操作で、姿勢を地表に合わせましょう。";
         }
      } else {
         feedback = landingFeedback_;
      }
   }

   feedbackText.SetText(std::move(feedback));
}

TutorialGuidePresenter::GuideText TutorialGuidePresenter::BuildGuideText(
   const TutorialGuideState& state, Phase displayedPhase) {
   const auto& controls = state.controls;

   switch (displayedPhase) {
      case Phase::DrivingIntro:
         return {"走行", "地上では自動で前進し、徐々に最高速度へ近づきます。\n"
                         "練習中は、左下の速度メーターを確認しましょう。", {}, true};
      case Phase::DriftIntro: {
         const std::string intro = controls.usesDriftButton
                                      ? "ドリフト操作を押しながら曲がりましょう。\n"
                                      : "同じ方向へ曲がり続けると、ドリフトします。\n";
         const std::string release = controls.usesDriftButton ? "ドリフト操作を離す" : "旋回入力を戻す";
         return {"ドリフト", intro + "ターボがたまったら、" + release + "と発動します。\n"
                                   "ターボで最高速度へ早く到達できます。",
            controls.DriftPrompt(), true};
      }
      case Phase::DriftPractice: {
         const std::string release = controls.usesDriftButton ? "ドリフト操作を離す" : "旋回入力を戻す";
         return {"ドリフト練習", "ターボがたまったら、" + release + "と発動します。",
            controls.DriftPrompt()};
      }
      case Phase::JumpIntro:
         return {"ジャンプ", "速度が速いほど遠くへ飛べます。", controls.JumpPrompt(), true};
      case Phase::JumpPractice:
         return {"ジャンプ練習", "一度ジャンプして、最初の惑星へ着地しましょう。", controls.JumpPrompt()};
      case Phase::AirControlIntro:
         return {"空中の姿勢操作", "空中では機体を前後・左右に回転できます。\n"
                                  "車体の底を地表と平行にすると、着地で減速しません。\n"
                                  "大きく傾いたまま着地すると減速します。",
            controls.AirPrompts(), true};
      case Phase::AirControlPractice: {
         auto prompts = controls.JumpPrompt();
         prompts.AppendLine(controls.AirPrompts());
         return {"空中の姿勢操作を練習", "ジャンプして機体を傾け、最初の惑星へ着地しましょう。",
            std::move(prompts)};
      }
      case Phase::GoalGuidanceIntro:
         return {"ミニマップ", "画面右下で、二つ目の惑星にあるゴールと距離を確認しましょう。",
            GameEngine::FormatInputPrompt(controls.view, "ミニマップの回転"), true};
      case Phase::PlanetTransfer: {
         auto prompts = controls.JumpPrompt();
         prompts.AppendLine(controls.AirPrompts());
         return {"惑星間ジャンプ", "二つ目の惑星に向けてジャンプしましょう。\n"
                                  "車体の底を地表に合わせて着地します。",
            std::move(prompts)};
      }
      case Phase::Goal:
         return {"ゴールへ", "ミニマップを見ながら、赤い旗を目指しましょう。",
            state.isAirborne ? controls.AirPrompts() : GameEngine::InputPrompt{}};
      case Phase::Complete:
         if (state.transitionFailed) {
            return {"チュートリアル完了", "次のシーンを開けませんでした。",
               GameEngine::FormatInputPrompt(controls.confirm, "再試行")};
         }
         return {"チュートリアル完了", "ゴールに到着しました。まもなくレースを開始します。", {}};
   }

   return {};
}

void TutorialGuidePresenter::ShowDriftResult(bool fired) {
   driftFeedback_ = fired ? "ミニターボ発動！　速度メーターの上昇を確認しましょう。"
                          : "もう少し長くドリフトしてから、旋回入力を戻しましょう。";
   driftFeedbackRemaining_ = 1.5f;
}

void TutorialGuidePresenter::ShowReturnToSource() {
   landingFeedback_ += "\n元の惑星に戻りました。ミニマップを見て、二つ目の惑星へもう一度ジャンプしましょう。";
}
}
