#include "GameProject/App/Component/Tutorial/TutorialGuidePresenter.h"
#include "GameEngine/Scene/SceneWorld.h"
#include "GameEngine/Utility/NamedValue.h"
#include "GameProject/App/Component/Rendering/ProjectedBounds.h"
#include "GameProject/App/Component/Vehicle/VehicleLandingBoost.h"
#include "GameEngine/Object/Component/UI/UIAnimationTypes.h"
#include "GameEngine/Object/Component/UI/UITextComponent.h"
#include "GameEngine/Framework/EngineContext.h"
#include "GameEngine/Graphics/Renderer/Renderer.h"
#include "GameEngine/Object/Component/Base/TransformComponent.h"
#include "GameEngine/Object/Component/Rendering/MaterialComponent.h"
#include "GameEngine/Object/Component/Rendering/MeshComponent.h"
#include "GameEngine/Object/Component/Rendering/RenderComponent.h"
#include "GameEngine/Object/Object.h"
#include "GameEngine/Object/Sprite/Sprite.h"
#include "GameEngine/Scene/Camera/Camera.h"
#include "GameEngine/Window/Window.h"
#include <algorithm>
#include <limits>
#include <utility>

namespace App {
void TutorialGuideView::Bind(
   GameEngine::SceneWorld& sceneWorld, const TutorialGuideIds& ids, GameEngine::UITextComponent* text) {
   const auto findText = [&sceneWorld](const std::string& id) {
      auto* object = sceneWorld.FindObjectById(id);
      return object ? object->GetComponent<GameEngine::UITextComponent>() : nullptr;
   };
   const auto findSprite = [&sceneWorld](const std::string& id) {
      return dynamic_cast<GameEngine::Sprite*>(sceneWorld.FindObjectById(id));
   };
   *this = {.heading = findText(ids.headingObjectId),
      .body = text,
      .prompts = findText(ids.promptObjectId),
      .nextPrompt = findText(ids.nextPromptObjectId),
      .feedback = findText(ids.feedbackObjectId),
      .backdrop = findSprite(ids.backdropObjectId),
      .nextMeterTrack = findSprite(ids.nextMeterTrackObjectId),
      .nextMeterFill = findSprite(ids.nextMeterFillObjectId)};

   std::ranges::transform(ids.backdropFrameObjectIds, backdropFrames.begin(), findSprite);
}

bool TutorialGuideView::IsReady() const {
   const bool hasSprites = std::ranges::all_of(SpriteElements(), [](const GameEngine::Sprite* sprite) {
      const auto* material = sprite ? sprite->GetComponent<GameEngine::MaterialComponent>() : nullptr;
      return material && material->GetMaterial();
   });
   const bool hasGuide = std::ranges::all_of(TextElements(), [](const GameEngine::UITextComponent* text) {
      return text && text->GetOwner().GetComponent<GameEngine::TransformComponent>();
   });

   return hasSprites && hasGuide && nextMeterTrack->GetComponent<GameEngine::RenderComponent>() &&
          nextMeterFill->GetComponent<GameEngine::RenderComponent>();
}

namespace {
struct DriftInstructions {
   const char* introduction;
   const char* release;
   const char* ready;
   const char* charging;
   const char* waiting;
};

constexpr DriftInstructions kDriftInstructions[] = {
   {"同じ方向へ曲がり続けると、ドリフトします。\n", "旋回入力を戻す", "ターボ準備OK！　旋回入力を戻すと発動！",
      "ドリフト中…　同じ方向へ曲がり続けてターボをためましょう。", "同じ方向へ曲がり続けると、ドリフトが始まります。"},
   {"ドリフト操作を押しながら曲がりましょう。\n", "ドリフト操作を離す", "ターボ準備OK！　ドリフト操作を離すと発動！",
      "ドリフト中…　操作を押し続けてターボをためましょう。", "ドリフト操作を押しながら曲がりましょう。"},
};

constexpr const char* kAirRotationHint = "ピッチやロールの操作で、機体を回転させましょう。";

constexpr float kTextGapPixels = 16.0f;
constexpr float kNextMeterGapPixels = 6.0f;
constexpr float kBackdropPaddingPixels = 24.0f;
constexpr float kBackdropBorderPixels = 2.0f;
constexpr float kOverlapOpacity = 0.5f;

bool OverlapsVehicle(
   const GameEngine::Sprite& backdrop, const GameEngine::Object& player, const GameEngine::SceneDrawContext& context) {
   const auto* render = player.GetComponent<GameEngine::RenderComponent>();
   const auto* transform = player.GetComponent<GameEngine::TransformComponent>();
   const auto* mesh = player.GetComponent<GameEngine::MeshComponent>();
   const auto* model = mesh ? mesh->GetModelAsset() : nullptr;

   if (!context.camera || !render || !render->IsEnabled() || !transform || !model) {
      return false;
   }

   const auto settings = render->DescribeSettings();

   if (!settings.visible || !settings.autoRender) {
      return false;
   }

   const auto world = transform->ComposeWorldMatrix(transform->HasWorldMatrixOverride()
                                                       ? transform->GetWorldMatrixOverride()
                                                       : GameEngine::MakeAffineMatrix(transform->GetLocalPose()));
   const auto halfViewport = context.renderer.GetUIViewportSize() * 0.5f;
   constexpr GameEngine::Vector2 kCenter{
      GameEngine::Window::kUiReferenceWidth * 0.5f, GameEngine::Window::kUiReferenceHeight * 0.5f};
   constexpr float kInfinity = std::numeric_limits<float>::infinity();
   GameEngine::Vector2 minimum{kInfinity, kInfinity};
   GameEngine::Vector2 maximum{-kInfinity, -kInfinity};

   // UIの基準領域は画面中央に固定される。縦横比が変わっても、中心からの距離は実際の表示範囲で換算する。
   const bool projected =
      VisitProjectedBounds(*model, world * context.camera->GetViewProjectionMatrix(), [&](const auto& point) {
         const float x = kCenter.x + halfViewport.x * (point.x / point.w);
         const float y = kCenter.y - halfViewport.y * (point.y / point.w);
         minimum.x = std::min(minimum.x, x);
         minimum.y = std::min(minimum.y, y);
         maximum.x = std::max(maximum.x, x);
         maximum.y = std::max(maximum.y, y);
      });

   const auto position = backdrop.GetPosition();
   const GameEngine::Vector2 topLeft{position.x, -position.y};
   const auto bottomRight = topLeft + backdrop.GetSize();
   return projected && maximum.x > topLeft.x - kBackdropBorderPixels &&
          minimum.x < bottomRight.x + kBackdropBorderPixels && maximum.y > topLeft.y - kBackdropBorderPixels &&
          minimum.y < bottomRight.y + kBackdropBorderPixels;
}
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

   // フェードアウト中は着地前の操作案内を保ち、入力の割り当てだけは最新の状態を反映する。
   if (*displayedPhase_ == state.phase) {
      displayedAirborne_ = state.isAirborne;
   }

   // 課題が切り替わったフレームでも、フェード中の「次へ」に決定入力の反転を表示する。
   auto guide = BuildGuideText(state);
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

   // 重なりが解けた後だけ徐々に戻し、枠の近くで車体が揺れても案内が明滅しないようにする。
   overlapOpacity_ = std::min(1.0f, overlapOpacity_ + (1.0f - kOverlapOpacity) * visibilityStep);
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

void TutorialGuidePresenter::ApplyGuideOpacity(
   const TutorialGuideView& view, const GameEngine::Object& player, const GameEngine::SceneDrawContext& context) {
   if (OverlapsVehicle(*view.backdrop, player, context)) {
      overlapOpacity_ = kOverlapOpacity;
   }

   const float visibility =
      overlapOpacity_ * GameEngine::EvaluateUIEasing(guideVisibility_, GameEngine::UIEasingType::EaseInOutSine);

   // シーン側で調整された基準アルファを保ったまま、遷移と重なりの係数を掛ける。
   const auto elements = view.TextElements();

   for (size_t index = 0; index < elements.size(); ++index) {
      elements[index]->SetOpacity(textBaseOpacities_[index] * visibility);
   }

   const auto spriteElements = view.SpriteElements();

   for (size_t index = 0; index < spriteElements.size(); ++index) {
      auto* material = spriteElements[index]->GetComponent<GameEngine::MaterialComponent>()->EditMaterial();
      auto color = material->GetColor();
      const float opacity = spriteBaseOpacities_[index] * visibility;

      if (color.w != opacity) {
         color.w = opacity;
         material->SetColor(color);
      }
   }
}

void TutorialGuidePresenter::ShowLandingResult(LandingResult result) {
   constexpr GameEngine::NamedValue<LandingResult> kLandingFeedback[] = {
      {"着地成功！　地表に姿勢を合わせて、速度を維持できました。", LandingResult::Success},
      {"着地成功！　地表に姿勢を合わせて、速度を維持できました。", LandingResult::Normal},
      {"車体が傾いていたため減速しました。空中で姿勢を整えて着地しましょう。", LandingResult::Failure},
   };

   if (const auto* text = GameEngine::NameForValue(result, kLandingFeedback, nullptr)) {
      landingFeedback_ = text;
   }
}

void TutorialGuidePresenter::UpdateFeedback(
   const TutorialGuideState& state, GameEngine::UITextComponent& feedbackText) {
   std::string feedback;

   if (state.phase == Phase::DriftPractice) {
      const auto& instructions = kDriftInstructions[state.controls.usesDriftButton];
      const std::pair<bool, std::string_view> variants[] = {
         {state.canFireMiniTurbo, instructions.ready},
         {state.isDrifting, instructions.charging},
         {driftFeedbackRemaining_ > 0.0f, driftFeedback_},
         {true, instructions.waiting},
      };
      const auto variant = std::ranges::find_if(variants, [](const auto& entry) { return entry.first; });
      feedback = "ミニターボ　" + std::to_string(state.miniTurboCount) + " / " +
                 std::to_string(state.requiredMiniTurbos) + "\n";
      feedback += variant->second;
   } else {
      struct FeedbackRule {
         Phase phase;
         bool condition;
         std::string_view text;
      };

      // 同じ課題に複数の条件が合う場合は、達成済みなど先に並んだ案内を優先する。
      const FeedbackRule rules[] = {
         {Phase::JumpPractice, state.isAirborne, "ジャンプ中！　この惑星に着地してみましょう。"},
         {Phase::JumpPractice, true, "ジャンプ 0 / 1"},
         {Phase::AirControlPractice, state.airRotationPerformed, "姿勢を整えて、最初の惑星へ着地しましょう。"},
         {Phase::AirControlPractice, state.isAirborne, kAirRotationHint},
         {Phase::AirControlPractice, true, "空中回転 0 / 1　ピッチかロールを試しましょう。"},
      };
      const auto rule = std::ranges::find_if(
         rules, [&](const FeedbackRule& entry) { return entry.phase == state.phase && entry.condition; });

      if (rule != std::end(rules)) {
         feedback = rule->text;
      } else if (state.phase == Phase::PlanetTransfer || state.phase == Phase::Goal) {
         constexpr const char* kAlignmentHints[] = {
            "ピッチやロールの操作で、姿勢を地表に合わせましょう。",
            "姿勢OK！　車体の底と地表を平行に保ちましょう。",
         };
         feedback = state.isAirborne ? kAlignmentHints[state.aligned] : landingFeedback_;
      }
   }

   feedbackText.SetText(std::move(feedback));
}

TutorialGuidePresenter::GuideText TutorialGuidePresenter::BuildGuideText(const TutorialGuideState& state) const {
   struct GuideDefinition {
      Phase phase;
      const char* heading;
      const char* body;
      bool showNext = false;
      bool drift = false;
      bool jump = false;
      bool air = false;
      bool navigation = false;
      bool retry = false;
   };

   constexpr GuideDefinition kGuides[] = {
      {.phase = Phase::DrivingIntro,
         .heading = "走行",
         .body = "地上では自動で前進し、徐々に最高速度へ近づきます。\n"
                 "練習中は、左下の速度メーターを確認しましょう。",
         .showNext = true},
      {.phase = Phase::DriftIntro,
         .heading = "ドリフト",
         .body = "\nターボで最高速度へ早く到達できます。",
         .showNext = true,
         .drift = true},
      {.phase = Phase::DriftPractice, .heading = "ドリフト練習", .body = "", .drift = true},
      {.phase = Phase::JumpIntro,
         .heading = "ジャンプ",
         .body = "速度が速いほど遠くへ飛べます。",
         .showNext = true},
      {.phase = Phase::JumpPractice,
         .heading = "ジャンプ練習",
         .body = "一度ジャンプして、最初の惑星へ着地しましょう。",
         .jump = true},
      {.phase = Phase::AirControlIntro,
         .heading = "空中の姿勢操作",
         .body = "空中では機体を前後・左右に回転できます。\n"
                 "車体の底を地表と平行にすると、着地で減速しません。\n"
                 "大きく傾いたまま着地すると減速します。",
         .showNext = true},
      {.phase = Phase::AirControlPractice,
         .heading = "空中の姿勢操作を練習",
         .body = "ジャンプして機体を傾け、最初の惑星へ着地しましょう。",
         .jump = true,
         .air = true},
      {.phase = Phase::GoalGuidanceIntro,
         .heading = "ゴールの見つけ方",
         .body = "車体の上の白い矢印が、ゴールの方向を示します。\n"
                 "右下のミニマップでは、緑の矢印が自分の車、\n"
                 "オレンジの輪がゴールです。",
         .showNext = true},
      {.phase = Phase::PlanetTransfer,
         .heading = "惑星間ジャンプ",
         .body = "二つ目の惑星を目指しましょう。",
         .jump = true,
         .navigation = true},
      {.phase = Phase::Goal,
         .heading = "ゴールへ",
         .body = "ミニマップと矢印を頼りに、ゴールを目指しましょう。",
         .navigation = true},
      {.phase = Phase::Complete,
         .heading = "チュートリアル完了",
         .body = "次のシーンを開けませんでした。",
         .retry = true},
      {.phase = Phase::Complete,
         .heading = "チュートリアル完了",
         .body = "ゴールに到着しました。まもなくレースを開始します。"},
   };
   const auto definition = std::ranges::find_if(kGuides, [&](const GuideDefinition& entry) {
      return entry.phase == displayedPhase_ && (!entry.retry || state.transitionFailed);
   });

   if (definition == std::end(kGuides)) {
      return {};
   }

   const auto& controls = state.controls;
   GuideText guide{definition->heading, definition->body, {}, definition->showNext};

   if (definition->drift) {
      const auto& instructions = kDriftInstructions[controls.usesDriftButton];
      guide.body = std::string(definition->showNext ? instructions.introduction : "") + "ターボがたまったら、" +
                   instructions.release + "と発動します。" + definition->body;
   }

   // 説明中は「長押しで次へ」だけを案内し、練習に切り替わってから操作の割り当てを表示する。
   if (guide.showNext) {
      return guide;
   }

   if (definition->drift) {
      guide.prompts = controls.DriftPrompt();
   }

   if (definition->jump && !displayedAirborne_) {
      guide.prompts = controls.JumpPrompt();
   }

   // ゴールへ向かう間は、離陸したら地図の回転から着地に必要な姿勢操作に切り替える。
   if (definition->air || (definition->navigation && displayedAirborne_)) {
      guide.prompts.AppendLine(controls.AirPrompts());
   } else if (definition->navigation) {
      guide.prompts.AppendLine(GameEngine::FormatInputPrompt(controls.view, "地図を回す"));
   }

   if (definition->retry) {
      guide.prompts = GameEngine::FormatInputPrompt(controls.confirm, "再試行");
   }

   return guide;
}

void TutorialGuidePresenter::ShowDriftResult(bool fired) {
   constexpr const char* kDriftResults[] = {
      "もう少し長くドリフトしてから、旋回入力を戻しましょう。",
      "ミニターボ発動！　速度メーターの上昇を確認しましょう。",
   };
   driftFeedback_ = kDriftResults[fired];
   driftFeedbackRemaining_ = 1.5f;
}

void TutorialGuidePresenter::ShowReturnToSource() {
   landingFeedback_ += "\n元の惑星に戻りました。ミニマップを見て、二つ目の惑星へもう一度ジャンプしましょう。";
}
}
