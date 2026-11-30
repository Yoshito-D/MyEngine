#include "GameEngine/pch.h"
#include <cstdint>
#include "GameEngine/Graphics/PostProcess/PostProcessManager.h"
#include "GameEngine/Graphics/PostProcess/PostProcess.h"
#include "GameEngine/Graphics/PostProcess/Grayscale.h"
#include "GameEngine/Graphics/PostProcess/RadialBlur.h"
#include "GameEngine/Graphics/PostProcess/GaussFilter.h"
#include "GameEngine/Graphics/PostProcess/Vignette.h"
#include "GameEngine/Graphics/PostProcess/ChromaticAberration.h"
#include "GameEngine/Graphics/PostProcess/ShockWave.h"
#include "GameEngine/Graphics/PostProcess/Pixelation.h"
#include "GameEngine/Graphics/PostProcess/SpeedLine.h"
#include "GameEngine/Graphics/PostProcess/Bloom.h"
#include "GameEngine/Graphics/PostProcess/BoxFilter.h"
#include "GameEngine/Graphics/PostProcess/LinearToSRGB.h"
#include "GameEngine/Graphics/PostProcess/Outline.h"
#include "GameEngine/Graphics/PostProcess/AntiAliasing.h"
#include "GameEngine/Graphics/PostProcess/Dissolve.h"
#include "GameEngine/Graphics/PostProcess/WhiteNoise.h"
#include "GameEngine/Graphics/Pipeline/PipelineManager.h"
#include "GameEngine/Utility/Logger.h"
#include <nlohmann/json.hpp>
#include <fstream>
#include <algorithm>
#include <unordered_map>
#include <unordered_set>

#ifdef USE_IMGUI
#include <imgui/imgui.h>
#include "GameEngine/Editor/ImGui/ImGuiHelper.h"
#include "GameEngine/Framework/EngineContext.h"
#endif

using json = nlohmann::json;

namespace {
// wstringからstringへの変換
std::string WStringToString(const std::wstring& wstr) {
   if (wstr.empty()) {
      return std::string();
   }

   std::int32_t size_needed = WideCharToMultiByte(CP_UTF8, 0, &wstr[0], (std::int32_t)wstr.size(), NULL, 0, NULL, NULL);
   std::string strTo(size_needed, 0);
   WideCharToMultiByte(CP_UTF8, 0, &wstr[0], (std::int32_t)wstr.size(), &strTo[0], size_needed, NULL, NULL);
   return strTo;
}

#ifdef USE_IMGUI
const char* LocalizeEditorText(const char* japanese, const char* english) {
   return GameEngine::ImGuiHelper::Localize({japanese, english});
}

const char* LocalizeEffectName(const std::string& id, const std::string& fallback) {
   static const std::unordered_map<std::string, GameEngine::ImGuiHelper::LocalizedText> names = {
      {"radialBlur", {"放射ブラー", "Radial Blur"}}, {"grayscale", {"グレースケール", "Grayscale"}},
      {"gaussFilter", {"ガウシアンフィルター", "Gauss Filter"}}, {"boxFilter", {"ボックスフィルター", "Box Filter"}},
      {"chromaticAberration", {"色収差", "Chromatic Aberration"}}, {"vignette", {"ビネット", "Vignette"}},
      {"shockWave", {"ショックウェーブ", "Shock Wave"}}, {"outline", {"アウトライン", "Outline"}},
      {"pixelation", {"ピクセル化", "Pixelation"}}, {"speedLine", {"集中線", "Speed Line"}},
      {"bloom", {"ブルーム", "Bloom"}}, {"whiteNoise", {"ホワイトノイズ", "White Noise"}},
      {"dissolve", {"ディゾルブ", "Dissolve"}}, {"antiAliasing", {"アンチエイリアシング", "Anti Aliasing"}},
      {"linearToSrgb", {"リニアからsRGB", "Linear to sRGB"}}};

   const auto it = names.find(id);
   return it != names.end() ? GameEngine::ImGuiHelper::Localize(it->second) : fallback.c_str();
}

std::string StableEditorLabel(const char* japanese, const char* english, const char* id) {
   return std::string(LocalizeEditorText(japanese, english)) + "###" + id;
}
#endif
}

namespace GameEngine {

void PostProcessManager::Initialize(
   GraphicsDevice* device, OffscreenRenderTarget* renderTarget, const PipelineManager* pipelineManager) {
   device_ = device;
   renderTarget_ = renderTarget;
   pipelineManager_ = pipelineManager;
   RegisterDefaultEffectFactories();
}

void PostProcessManager::RegisterDefaultEffectFactories() {
   if (effectFactoriesRegistered_) return;

   // JSONはC++型を直接生成できないため、安定したclassNameから所有権付きインスタンスを作る
   // ファクトリー表を一度だけ登録する。
   effectFactoryRegistry_.RegisterFactory("RadialBlur", [] { return std::make_unique<RadialBlur>(); });
   effectFactoryRegistry_.RegisterFactory("Grayscale", [] { return std::make_unique<Grayscale>(); });
   effectFactoryRegistry_.RegisterFactory("GaussFilter", [] { return std::make_unique<GaussFilter>(); });
   effectFactoryRegistry_.RegisterFactory(
      "ChromaticAberration", [] { return std::make_unique<ChromaticAberration>(); });
   effectFactoryRegistry_.RegisterFactory("Vignette", [] { return std::make_unique<Vignette>(); });
   effectFactoryRegistry_.RegisterFactory("ShockWave", [] { return std::make_unique<ShockWave>(); });
   effectFactoryRegistry_.RegisterFactory("Pixelation", [] { return std::make_unique<Pixelation>(); });
   effectFactoryRegistry_.RegisterFactory("SpeedLine", [] { return std::make_unique<SpeedLine>(); });
   effectFactoryRegistry_.RegisterFactory("Bloom", [] { return std::make_unique<Bloom>(); });
   effectFactoryRegistry_.RegisterFactory("BoxFilter", [] { return std::make_unique<BoxFilter>(); });
   effectFactoryRegistry_.RegisterFactory("LinearToSRGB", [] { return std::make_unique<LinearToSRGB>(); });
   effectFactoryRegistry_.RegisterFactory("Outline", [] { return std::make_unique<Outline>(); });
   effectFactoryRegistry_.RegisterFactory("AntiAliasing", [] { return std::make_unique<AntiAliasing>(); });
   effectFactoryRegistry_.RegisterFactory("Dissolve", [] { return std::make_unique<Dissolve>(); });
   effectFactoryRegistry_.RegisterFactory("WhiteNoise", [] { return std::make_unique<WhiteNoise>(); });

   effectFactoriesRegistered_ = true;
}

bool PostProcessManager::LoadEffectsFromJson(const std::wstring& definitionFilePath) {
   std::string path = WStringToString(definitionFilePath);
   std::ifstream file(path);

   if (!file.is_open()) {
      Logger::Error("[PostProcessManager] Failed to open post-process registry: " + path);
      return false;
   }

   try {
      json effectsJson;
      file >> effectsJson;

      if (!effectsJson.contains("postProcessEffects") || !effectsJson["postProcessEffects"].is_array()) {
         Logger::Error("[PostProcessManager] Post-process registry is missing required array: postProcessEffects");
         return false;
      }

      // 不正な一件で走査を打ち切らず、他のエフェクトも検証して設定エラーをまとめて報告する。
      bool loadedAny = false;
      bool allSucceeded = true;
      size_t effectIndex = 0;
      std::unordered_set<std::string> loadedEffectIds;

      for (const auto& effectDef : effectsJson["postProcessEffects"]) {
         const std::string entryLabel = path + "#postProcessEffects[" + std::to_string(effectIndex) + "]";
         ++effectIndex;

         if (!effectDef.is_object()) {
            Logger::Error("[PostProcessManager] Effect registry entry is not an object: " + entryLabel);
            allSucceeded = false;
            continue;
         }

         EffectDefinition definition;
         definition.name = effectDef.value("name", "");
         definition.className = effectDef.value("className", "");
         definition.id = effectDef.value("id", definition.className);
         definition.priority = effectDef.value("priority", 0);
         definition.enabled = effectDef.value("enabled", true);
         definition.pipelineName = effectDef.value("pipelineName", "");
         definition.rootSignatureName = effectDef.value("rootSignatureName", "");

         if (definition.name.empty() || definition.className.empty() || definition.id.empty() ||
             definition.pipelineName.empty() || definition.rootSignatureName.empty()) {
            Logger::Error("[PostProcessManager] Effect registry entry is missing required fields: " + entryLabel);
            allSucceeded = false;
            continue;
         }

         if (!loadedEffectIds.insert(definition.id).second) {
            // 表示名は翻訳等で変わり得るため、シーン保存に使う安定IDだけを一意制約とする。
            Logger::Error("[PostProcessManager] Duplicate post-process effect id: " + definition.id);
            allSucceeded = false;
            continue;
         }

         // クラス名からエフェクトインスタンスを作成
         auto effect = CreateEffectByClassName(definition.className);

         if (!effect) {
            Logger::Error("[PostProcessManager] Unknown post-process effect class: " + definition.className);
            allSucceeded = false;
            continue;
         }

         effect->Initialize(device_, renderTarget_);

         if (!ConfigureEffectPipeline(effect.get(), definition.pipelineName, definition.rootSignatureName)) {
            Logger::Error("[PostProcessManager] Failed to configure post-process effect: " + definition.name);
            allSucceeded = false;
            continue;
         }

         RegisterEffect(std::move(effect), definition);
         loadedAny = true;
      }

      if (!loadedAny) {
         Logger::Error("[PostProcessManager] Post-process registry did not load any effects: " + path);
         return false;
      }

      return allSucceeded;
   } catch (const std::exception& e) {
      Logger::Error(
         "[PostProcessManager] Exception loading post-process registry " + path + ": " + std::string(e.what()));
      return false;
   } catch (...) {
      Logger::Error("[PostProcessManager] Unknown exception loading post-process registry: " + path);
      return false;
   }
}

bool PostProcessManager::ConfigureEffectPipeline(
   PostProcess* effect, const std::string& pipelineName, const std::string& rootSignatureName) {
   if (!effect || pipelineName.empty() || !pipelineManager_) {
      Logger::Error("[PostProcessManager] Invalid post-process pipeline configuration request.");
      return false;
   }

   auto* pipeline = pipelineManager_->GetPipeline(pipelineName);
   auto* rootSignature = pipelineManager_->GetRootSignature(rootSignatureName);

   if (!pipeline || !rootSignature) {
      Logger::Error("[PostProcessManager] Pipeline or root signature not found: pipeline=" + pipelineName +
                    ", rootSignature=" + rootSignatureName);
      return false;
   }

   // ルート引数の物理番号はJSON定義へ閉じ込め、エフェクト側には意味名から解決した番号だけを渡す。
   const auto cbSlot = pipelineManager_->ResolvePipelineRootParameter(pipelineName, "constantbuffer");
   const auto inputSlot = pipelineManager_->ResolvePipelineRootParameter(pipelineName, "inputtexture");

   if (!cbSlot.has_value() || !inputSlot.has_value()) {
      Logger::Error("[PostProcessManager] Required post-process binding slots are missing: pipeline=" + pipelineName);
      return false;
   }

   // 深度とマスクは一部エフェクトだけの任意入力だが、対応するRootSignatureを選んだ場合は必須とする。
   const auto depthSlot = pipelineManager_->ResolvePipelineRootParameter(pipelineName, "depthtexture");
   const auto maskSlot = pipelineManager_->ResolvePipelineRootParameter(pipelineName, "masktexture");
   const auto auxiliarySlot = pipelineManager_->ResolvePipelineRootParameter(pipelineName, "auxiliarytexture");

   if (rootSignatureName == "PostProcessOutline" && !depthSlot.has_value()) {
      Logger::Error("[PostProcessManager] Outline post-process binding slot is missing: depthtexture");
      return false;
   }

   if (rootSignatureName == "PostProcessDissolve" && !maskSlot.has_value()) {
      Logger::Error("[PostProcessManager] Dissolve post-process binding slot is missing: masktexture");
      return false;
   }

   if (rootSignatureName == "PostProcessBloom" && !auxiliarySlot.has_value()) {
      Logger::Error("[PostProcessManager] Bloom post-process binding slot is missing: auxiliarytexture");
      return false;
   }

   effect->ConfigurePipeline(
      *pipeline, *rootSignature, cbSlot.value(), inputSlot.value(), depthSlot, maskSlot, auxiliarySlot);

   return true;
}

std::unique_ptr<PostProcess> PostProcessManager::CreateEffectByClassName(const std::string& className) {
   return effectFactoryRegistry_.Create(className);
}

void PostProcessManager::RegisterEffect(std::unique_ptr<PostProcess> effect, const EffectDefinition& definition) {
   auto& effectInfo = effects_.emplace_back(std::move(effect), definition.id, definition.name,
      definition.priority, definition.pipelineName);
   effectInfo.className = definition.className;
   effectInfo.enabled = definition.enabled;
   effectInfo.defaultEnabled = definition.enabled;
   effectInfo.defaultPriority = definition.priority;

   // レジストリ読込直後の値を既定スナップショットとして保持し、別シーン適用時に
   // 前シーンの未指定パラメータが残らないようにする。
   effectInfo.defaultSettings = effectInfo.effect ? effectInfo.effect->SerializeSettings() : nlohmann::json::object();
   SortEffectsByPriority();
}

void PostProcessManager::ApplyEffects(D3D12_GPU_DESCRIPTOR_HANDLE inputSrv) {
   if (effects_.empty()) return;

   // 実行中にenabled判定やnull判定を繰り返さないよう、現在有効な順序付きビューを先に作る。
   std::vector<EffectInfo*> enabledEffects;

   for (auto& effectInfo : effects_) {
      if (effectInfo.enabled && effectInfo.effect) {
         enabledEffects.push_back(&effectInfo);
      }
   }

   if (enabledEffects.empty()) return;

   // 最初はシーン色、以降は直前の出力SRVを入力にする。各ApplyはSwapBuffers後の
   // 別面へ書くため、同じテクスチャをSRVとRTVへ同時束縛しない。
   D3D12_GPU_DESCRIPTOR_HANDLE currentInputSrv = inputSrv;

   for (size_t i = 0; i < enabledEffects.size(); ++i) {
      auto* effectInfo = enabledEffects[i];

      // 現在入力中の面と反対側を次の描画先にする。
      renderTarget_->SwapBuffers();

      // エフェクトを適用
      effectInfo->effect->Apply(currentInputSrv);

      // 次のエフェクトのために、今回の出力を次の入力として設定
      if (i < enabledEffects.size() - 1) {
         currentInputSrv = renderTarget_->GetSrvHandleGpu();
      }
   }
}

void PostProcessManager::SetEffectEnabled(const std::string& name, bool enabled) {
   auto it = FindEffect(name);

   if (it != effects_.end()) {
      it->enabled = enabled;
   }
}

bool PostProcessManager::IsEffectEnabled(const std::string& name) const {
   auto it = FindEffect(name);
   return (it != effects_.end()) ? it->enabled : false;
}

void PostProcessManager::SetEffectPriority(const std::string& name, std::int32_t priority) {
   auto it = FindEffect(name);

   if (it != effects_.end()) {
      it->priority = priority;
      SortEffectsByPriority();
   }
}

std::int32_t PostProcessManager::GetEffectPriority(const std::string& name) const {
   auto it = FindEffect(name);
   return (it != effects_.end()) ? it->priority : -1;
}

const PostProcess* PostProcessManager::GetEffect(const std::string& name) const {
   auto it = FindEffect(name);
   return (it != effects_.end()) ? it->effect.get() : nullptr;
}

std::vector<std::string> PostProcessManager::GetEffectNames() const {
   std::vector<std::string> names;
   names.reserve(effects_.size());

   for (const auto& effectInfo : effects_) {
      names.push_back(effectInfo.name);
   }

   return names;
}

PostProcess* PostProcessManager::GetEffect(const std::string& name) {
   const auto it = FindEffect(name);
   return it != effects_.end() ? it->effect.get() : nullptr;
}

nlohmann::json PostProcessManager::SerializeSceneState() const {
   // 表示名やパイプライン名ではなく安定IDを保存し、名称変更後も同じエフェクトへ復元する。
   nlohmann::json stack = nlohmann::json::array();

   for (const auto& effectInfo : effects_) {
      if (!effectInfo.effect) {
         continue;
      }

      stack.push_back(nlohmann::json{{"id", effectInfo.id}, {"enabled", effectInfo.enabled},
         {"order", effectInfo.priority}, {"settings", effectInfo.effect->SerializeSettings()}});
   }

   return nlohmann::json{{"postProcessStack", std::move(stack)}};
}

bool PostProcessManager::ApplySceneState(const nlohmann::json& state) {
   if (!state.is_object()) {
      return false;
   }

   const auto stackIt = state.find("postProcessStack");

   if (stackIt == state.end()) {
      return ApplySceneState(nlohmann::json{{"postProcessStack", nlohmann::json::array()}});
   }

   if (!stackIt->is_array()) {
      return false;
   }

   std::unordered_map<std::string, const nlohmann::json*> entriesById;

   // エフェクトへ値を書き込む前に、外側の型・重複・整数範囲を全件検証する。
   for (const auto& entry : *stackIt) {
      if (!entry.is_object()) {
         return false;
      }

      const auto idIt = entry.find("id");

      if (idIt == entry.end() || !idIt->is_string()) {
         return false;
      }

      const std::string id = idIt->get<std::string>();

      if (id.empty() || entriesById.contains(id)) {
         return false;
      }

      if (std::none_of(effects_.begin(), effects_.end(), [&](const auto& effect) { return effect.id == id; })) {
         Logger::Error("[PostProcessManager] Scene references an unknown effect: " + id);
         return false;
      }

      if (const auto enabledIt = entry.find("enabled"); enabledIt != entry.end() && !enabledIt->is_boolean()) {
         return false;
      }

      if (const auto order = entry.find("order"); order != entry.end() &&
          (!order->is_number_integer() || order->get<double>() < std::numeric_limits<std::int32_t>::min() ||
             order->get<double>() > std::numeric_limits<std::int32_t>::max())) {
         Logger::Error("[PostProcessManager] Invalid scene effect order: " + id);
         return false;
      }

      if (const auto settingsIt = entry.find("settings"); settingsIt != entry.end() && !settingsIt->is_object()) {
         return false;
      }

      entriesById.emplace(id, &entry);
   }

   struct PreparedEffect {
      nlohmann::json settings;
      bool enabled;
      std::int32_t priority;
   };

   std::vector<PreparedEffect> prepared;
   prepared.reserve(effects_.size());

   for (const auto& effect : effects_) {
      // 共有GPU定数へ書き込む前に、GPUを持たない同じ型で既定値と指定値を検証する。
      try {
         auto candidate = CreateEffectByClassName(effect.className);
         const auto entry = entriesById.find(effect.id);
         PreparedEffect pending{effect.defaultSettings, effect.defaultEnabled, effect.defaultPriority};

         if (entry != entriesById.end()) {
            const auto& data = *entry->second;
            pending.enabled = data.value("enabled", pending.enabled);
            pending.priority = data.value("order", pending.priority);

            if (const auto settings = data.find("settings"); settings != data.end()) {
               pending.settings.update(*settings);
            }
         }

         if (!candidate || !candidate->DeserializeSettings(pending.settings)) {
            Logger::Error("[PostProcessManager] Invalid scene settings for effect: " + effect.id);
            return false;
         }

         prepared.push_back(std::move(pending));
      } catch (const std::exception& error) {
         Logger::Error("[PostProcessManager] Invalid scene settings for effect " + effect.id + ": " + error.what());
         return false;
      }
   }

   for (size_t index = 0; index < effects_.size(); ++index) {
      auto& effect = effects_[index];
      const auto& pending = prepared[index];

      if (!effect.effect->DeserializeSettings(pending.settings)) {
         Logger::Fail("[PostProcessManager] Could not apply validated settings: " + effect.id);
      }

      effect.enabled = pending.enabled;
      effect.priority = pending.priority;
   }

   SortEffectsByPriority();
   return true;
}

void PostProcessManager::RemoveEffect(const std::string& name) {
   auto it = FindEffect(name);

   if (it != effects_.end()) {
      effects_.erase(it);
   }
}

void PostProcessManager::ClearEffects() {
   effects_.clear();
}

void PostProcessManager::EnableAllEffects() {
   for (auto& effectInfo : effects_) {
      effectInfo.enabled = true;
   }
}

void PostProcessManager::DisableAllEffects() {
   for (auto& effectInfo : effects_) {
      effectInfo.enabled = false;
   }
}

#ifdef USE_IMGUI
bool PostProcessManager::ShowImGuiControls() {
   bool visible =
      EngineContext::GetEditorWindowVisibility("PostProcessManager", {"ポストプロセス", "Post Process Manager"}, false);

   if (!visible) {
      return false;
   }

   const nlohmann::json stateBeforeEditing = SerializeSceneState();
   const std::string windowLabel = StableEditorLabel("ポストプロセス", "Post Process Manager", "PostProcessManager");
   const bool drawContents = ImGui::Begin(windowLabel.c_str(), &visible);
   EngineContext::SetEditorWindowVisibility("PostProcessManager", visible);

   if (!drawContents) {
      ImGui::End();
      return false;
   }

   ImGui::Text("%s", LocalizeEditorText("ポストプロセス設定", "Post Process Control Panel"));
   ImGui::Separator();

   // 全体制御ボタン
   if (ImGui::Button(LocalizeEditorText("すべて有効", "Enable All"))) {
      EnableAllEffects();
   }

   ImGui::SameLine();

   if (ImGui::Button(LocalizeEditorText("すべて無効", "Disable All"))) {
      DisableAllEffects();
   }

   ImGui::Separator();

   // 各エフェクトの制御
   bool shouldSortEffects = false;

   for (auto& effectInfo : effects_) {
      ImGui::PushID(effectInfo.effect.get());

      const std::string effectLabel = std::string(LocalizeEffectName(effectInfo.id, effectInfo.name)) + "###Effect";

      if (ImGui::TreeNode(effectLabel.c_str())) {
         // 有効/無効チェックボックス
         ImGui::Checkbox(LocalizeEditorText("有効", "Enabled"), &effectInfo.enabled);

         // 優先度設定
         std::int32_t priority = effectInfo.priority;

         if (ImGui::SliderInt(LocalizeEditorText("実行順", "Priority"), &priority, 0, 100)) {
            effectInfo.priority = priority;
            shouldSortEffects = true;
         }

         // エフェクト固有のパラメータ編集
         if (effectInfo.effect) {
            effectInfo.effect->ImGuiEdit();
         }

         ImGui::TreePop();
      }

      ImGui::PopID();
   }

   if (shouldSortEffects) {
      SortEffectsByPriority();
   }

   ImGui::End();
   return stateBeforeEditing != SerializeSceneState();
}
#endif

auto PostProcessManager::FindEffect(const std::string& name) -> decltype(effects_.begin()) {
   return std::find_if(effects_.begin(), effects_.end(), [&name](const EffectInfo& info) { return info.name == name; });
}

auto PostProcessManager::FindEffect(const std::string& name) const -> decltype(effects_.cbegin()) {
   return std::find_if(
      effects_.cbegin(), effects_.cend(), [&name](const EffectInfo& info) { return info.name == name; });
}

void PostProcessManager::SortEffectsByPriority() {
   // 小さいpriorityほど先に適用し、配列順をそのままping-pongチェーンの実行順にする。
   std::sort(effects_.begin(), effects_.end(),
      [](const EffectInfo& a, const EffectInfo& b) { return a.priority < b.priority; });
}
}

namespace GameEngine {

PostProcessManager::EffectInfo::EffectInfo(std::unique_ptr<PostProcess> eff, const std::string& effectId,
   const std::string& effectName, std::int32_t prio, const std::string& pipeline)
   : effect(std::move(eff)), id(effectId), name(effectName), priority(prio), pipelineName(pipeline) {
}

} // namespace GameEngine
