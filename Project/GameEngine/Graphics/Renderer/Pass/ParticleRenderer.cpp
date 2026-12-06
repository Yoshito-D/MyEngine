#include "GameEngine/pch.h"
#include "GameEngine/Graphics/Renderer/Pass/ParticleRenderer.h"
#include "GameEngine/Graphics/Device/GraphicsDevice.h"
#include "GameEngine/Graphics/Pipeline/PipelineManager.h"
#include "GameEngine/Effects/Particles/ParticleSystem.h"
#include "GameEngine/Graphics/Resources/Texture.h"
#include "GameEngine/Graphics/Resources/Mesh.h"
#include "GameEngine/Assets/Model/ModelAsset.h"

namespace GameEngine {

void ParticleRenderer::Initialize(GraphicsDevice* device, const PipelineManager* pipelineManager) {
   device_ = device;
   pipelineManager_ = pipelineManager;
}

void ParticleRenderer::DrawParticle(const ParticleDrawData& particleData,
   std::function<void(const std::string&, BlendMode)> setPipelineFunc,
   std::function<void()> invalidatePipelineBindingFunc, D3D12_GPU_DESCRIPTOR_HANDLE sceneColorHandle,
   D3D12_GPU_DESCRIPTOR_HANDLE sceneDepthHandle) {
   ParticleSystem* particleSystem = particleData.particleSystem;

   if (!particleSystem) {
      Logger::Warning("[ParticleRenderer] ParticleSystem is null, skip draw");
      return;
   }

   // リボンも初回のGPUシミュレーション結果から履歴を作るため、描画数判定より先にComputeを実行する。
   particleSystem->DispatchGpuSimulation(pipelineManager_, particleData.simulate);

   // Compute PSOを設定するとRendererのグラフィックスPSOキャッシュと実コマンドリストが乖離する。
   // 後続のSetPipelineが必ずグラフィックスPSOを再設定できるよう、外部変更を明示的に通知する。
   if (invalidatePipelineBindingFunc) {
      invalidatePipelineBindingFunc();
   }

   // 親粒子の死亡後は本体数が0でも、切り離されたトレイルだけを描画する。
   const uint32_t activeCount = particleSystem->GetDrawParticleCount();
   const bool hasRibbon =
      particleSystem->DescribeTrailModule().IsEnabled() && particleSystem->GetRibbonIndexCount() > 0;

   if (activeCount == 0 && !hasRibbon) return;

   // Particleパイプラインを設定
   // マテリアルに blendMode が設定されていればそれを優先、なければ加算ブレンド
   auto* earlyMaterial = particleSystem->GetMaterial();
   const bool usesSceneRefraction = earlyMaterial && sceneColorHandle.ptr != 0 &&
                                    std::fabs(earlyMaterial->GetDistortionStrength()) > 0.0001f &&
                                    earlyMaterial->GetDistortionBlend() > 0.0f;
   const BlendMode resolvedBlendMode = earlyMaterial && earlyMaterial->GetBlendMode().has_value()
                                          ? earlyMaterial->GetBlendMode().value()
                                          : BlendMode::kBlendModeAdd;

   auto* cmdList = device_->GetCommandList();

   auto resolveSlot = [this](const char* semantic) -> std::optional<UINT> {
      if (!pipelineManager_) {
         Logger::Error(
            "[ParticleRenderer] PipelineManager is null while resolving root slot: " + std::string(semantic));
         return std::nullopt;
      }

      auto resolved = pipelineManager_->ResolvePipelineRootParameter("Particle", semantic);

      if (!resolved.has_value()) {
         Logger::Error(
            "[ParticleRenderer] Failed to resolve root slot: pipeline=Particle, semantic=" + std::string(semantic));
      }

      return resolved;
   };

   const auto materialSlot = resolveSlot("material");
   const auto instancingSlot = resolveSlot("instancing");
   const auto textureSlot = resolveSlot("texture");
   const auto sceneColorSlot = resolveSlot("scenecolor");
   const auto sceneDepthSlot = resolveSlot("scenedepth");
   const auto particleDrawSlot = resolveSlot("particledraw");

   if (!materialSlot || !instancingSlot || !textureSlot || !sceneColorSlot || !sceneDepthSlot || !particleDrawSlot) {
      return;
   }

   // 共有マテリアルのMap領域をパス間で書き換えると、GPUには最後の値しか届かない。
   // 描画モードはルート定数に記録し、同じ粒子・リボンを屈折と本体色の順に描画する。
   const auto drawPass = [&](BlendMode blendMode, UINT refractionPass) {
      setPipelineFunc("Particle", blendMode);
      cmdList->SetGraphicsRoot32BitConstant(particleDrawSlot.value(), refractionPass, 0);

      // マテリアル設定（ParticleMaterial）
      auto* material = particleSystem->GetMaterial();

      if (material && material->GetMaterialResource()) {
         cmdList->SetGraphicsRootConstantBufferView(
            materialSlot.value(), material->GetMaterialResource()->GetGPUVirtualAddress());
      }

      if (sceneColorHandle.ptr != 0) {
         // 描画前にコピーした色を参照し、現在書き込み中のRTVとの自己依存を避ける。
         cmdList->SetGraphicsRootDescriptorTable(sceneColorSlot.value(), sceneColorHandle);
      }

      if (sceneDepthHandle.ptr != 0) {
         cmdList->SetGraphicsRootDescriptorTable(sceneDepthSlot.value(), sceneDepthHandle);
      }

      // トレイルは本体を置き換えず、先に独立した履歴メッシュとして描画する。
      if (hasRibbon) {
         if (Texture* ribbonTexture = particleSystem->GetRibbonTexture()) {
            cmdList->SetGraphicsRootDescriptorTable(textureSlot.value(), ribbonTexture->GetTextureSrvHandleGpu());
         }

         cmdList->SetGraphicsRootDescriptorTable(
            instancingSlot.value(), particleSystem->GetRibbonInstancingSrvHandleGpu());
         const auto& vertexBufferView = particleSystem->GetRibbonVertexBufferView();
         const auto& indexBufferView = particleSystem->GetRibbonIndexBufferView();
         cmdList->IASetVertexBuffers(0, 1, &vertexBufferView);
         cmdList->IASetIndexBuffer(&indexBufferView);
         cmdList->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
         cmdList->DrawIndexedInstanced(particleSystem->GetRibbonIndexCount(), 1, 0, 0, 0);
      }

      if (activeCount == 0) return;

      // 本体は常にGPUシミュレーション出力を使い、トレイルの有無とは独立して描画する。
      if (Texture* texture = particleSystem->GetTexture()) {
         cmdList->SetGraphicsRootDescriptorTable(textureSlot.value(), texture->GetTextureSrvHandleGpu());
      }

      cmdList->SetGraphicsRootDescriptorTable(instancingSlot.value(), particleSystem->GetInstancingSrvHandleGpu());

      // メッシュ設定（Billboard用Quad または Model）
      const ModelAsset* modelAsset = particleSystem->GetModelAsset();

      if (modelAsset) {
         // OBJの頂点共有を維持したインデックス描画で、各岩の三角形を正しく再構成する。
         const auto& meshes = modelAsset->GetMeshData();

         for (size_t i = 0; i < meshes.size(); ++i) {
            cmdList->IASetVertexBuffers(0, 1, &modelAsset->GetVertexBufferView(i));
            cmdList->IASetIndexBuffer(&modelAsset->GetIndexBufferView(i));
            cmdList->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
            cmdList->DrawIndexedInstanced(static_cast<UINT>(meshes[i].indices.size()), activeCount, 0, 0, 0);
         }
      } else {
         // Billboardモードは共有Quadのインデックスを使い、頂点数を抑える。
         const Mesh* mesh = particleSystem->GetMesh();

         if (mesh) {
            cmdList->IASetVertexBuffers(0, 1, &mesh->GetVertexBufferView());
            cmdList->IASetIndexBuffer(&mesh->GetIndexBufferView());
            cmdList->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
            cmdList->DrawIndexedInstanced(mesh->GetIndexCount(), activeCount, 0, 0, 0);
         }
      }
   };

   // 背景だけをNormalブレンドで歪ませ、本体色には設定済みの輝度とブレンドを維持する。
   if (usesSceneRefraction) {
      drawPass(BlendMode::kBlendModeNormal, 1);
   }

   drawPass(resolvedBlendMode, 0);
}

} // namespace GameEngine
