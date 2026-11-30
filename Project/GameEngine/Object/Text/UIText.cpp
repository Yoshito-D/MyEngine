#include "GameEngine/pch.h"
#include "GameEngine/Object/Text/UIText.h"
#include "GameEngine/Object/Component/Rendering/RenderComponent.h"
#include "GameEngine/Object/Component/Base/TransformComponent.h"
#include "GameEngine/Object/Component/UI/UITextComponent.h"
#include <algorithm>

namespace GameEngine {

UIText::UIText() {
   // UIText単体で編集・レイアウト・描画できる最小コンポーネント構成を自動で保証する。
   auto* transformComponent = AddComponent<TransformComponent>();
   {
      auto pose = transformComponent->GetLocalPose();
      pose.scale = Vector3(1.0f, 1.0f, 1.0f);
      transformComponent->ApplyLocalPose(pose);
   }
   AddComponent<UITextComponent>();

   if (auto* renderComponent = AddComponent<RenderComponent>()) {
      {
         auto settings = renderComponent->DescribeSettings();
         settings.renderSpace = RenderComponent::RenderSpace::Screen;
         renderComponent->Configure(settings);
      }

      // HUD文字はシーンのポストエフェクトでにじませず、最終画面へ直接重ねる。
      {
         auto settings = renderComponent->DescribeSettings();
         settings.applyPostProcess = false;
         renderComponent->Configure(settings);
      }
   }

}

void UIText::Create(std::string text, const TextStyle& style) {
   if (auto* textComponent = GetTextComponent()) {
      textComponent->SetStyle(style);
      textComponent->SetText(std::move(text));
   }
}

void UIText::SetText(std::string text) {
   if (auto* textComponent = GetTextComponent()) {
      textComponent->SetText(std::move(text));
   }
}

void UIText::SetText(std::u8string_view text) {
   if (auto* textComponent = GetTextComponent()) {
      textComponent->SetText(text);
   }
}

UITextComponent* UIText::GetTextComponent() {
   return GetComponent<UITextComponent>();
}

} // namespace GameEngine
