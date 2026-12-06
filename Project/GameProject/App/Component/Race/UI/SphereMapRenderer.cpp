#include "GameEngine/pch.h"
#include "GameProject/App/Component/Race/UI/SphereMapRenderer.h"

#include "GameEngine/Graphics/Device/GraphicsDevice.h"
#include "GameEngine/Graphics/Pipeline/PipelineManager.h"
#include "GameEngine/Graphics/Renderer/Renderer.h"
#include <algorithm>
#include <array>
#include <cmath>

namespace {

constexpr std::uint32_t kSamplesPerUiPixel = 2;
constexpr std::array<float, 4> kNoEmission{};
constexpr GameEngine::Vector4 kApertureItem{0.f, 0.f, 0.f, -1.f}; ///< 半径欄の-1は円周を描く。
constexpr float kArrowItem = -2.f; ///< 半径欄の-2は立体矢印を描く。
constexpr char kPipeline[] = "SphereMap";

GameEngine::Vector2 ProjectSphereAxis(float axis, float depth, float radius, float denominator) {
   // 光点への投影中心を使うと手前や画面端の球が欠けるため、球への接線から区間の中心と半幅を求める。
   return {axis * depth / denominator, radius * std::sqrt(denominator + axis * axis) / denominator};
}

} // namespace

namespace App {
using namespace GameEngine;

void SphereMapRenderer::BeginFrame() {
   submitted_ = false;
}

void SphereMapRenderer::Submit(const SphereMapFrame& frame) {
   constexpr auto kMaxSize = D3D12_REQ_TEXTURE2D_U_OR_V_DIMENSION / kSamplesPerUiPixel;

   if (frame.width <= 2 || frame.height <= 2 || frame.width > kMaxSize || frame.height > kMaxSize ||
       !std::isfinite(frame.displayScale) || frame.displayScale <= 0.f ||
       !std::isfinite(frame.focalLength) || frame.focalLength <= 0.f ||
       !std::isfinite(frame.nearDepth) || frame.nearDepth <= 0.f ||
       !std::isfinite(frame.apertureRadius) || frame.apertureRadius <= 0.f ||
       !std::isfinite(frame.projectionCenter.x) || !std::isfinite(frame.projectionCenter.y) ||
       frame.projectionCenter.x - frame.apertureRadius < 0.f || frame.projectionCenter.y - frame.apertureRadius < 0.f ||
       frame.projectionCenter.x + frame.apertureRadius > static_cast<float>(frame.width) ||
       frame.projectionCenter.y + frame.apertureRadius > static_cast<float>(frame.height)) {
      Logger::Fail("SphereMap: invalid panel dimensions, display scale, aperture or perspective projection");
   }

   frame_ = frame;
   submitted_ = true;
}

void SphereMapRenderer::Prepare(Renderer& renderer, FrameContext& context) {
   if (!submitted_) return;

   const auto* frame = &frame_;
   const auto uiViewportSize = renderer.GetUIViewportSize();

   const auto texture = Render(*context.device, *context.pipelineManager, context.offscreenRenderTarget->GetFormat());
   // 球体マップの描画先から、描画途中のシーンの色・深度へ戻す。
   context.offscreenRenderTarget->BindPreservingContents(true);
   context.invalidatePipelineBindingFunc();

   // 合成時だけ同じ倍率を使い、投影と画面上の円形背景を揃える。
   const auto size = Vector2{static_cast<float>(frame->width), static_cast<float>(frame->height)} * frame->displayScale;
   const Vector2 bottomRight{(uiViewportSize.x + Window::kUiReferenceWidth) * 0.5f,
      (uiViewportSize.y + Window::kUiReferenceHeight) * 0.5f};
   const Vector2 origin{bottomRight.x - frame->margin - size.x, bottomRight.y - frame->margin - size.y};
   const auto identity = MakeIdentity4x4();
   const float radius = frame->apertureRadius * frame->displayScale;
   const auto center = origin + frame->projectionCenter * frame->displayScale;
   const auto background = context.textRenderer->QueueQuad({2.f * radius, 2.f * radius},
      MakeTranslateMatrix({center.x - radius, center.y - radius, 0.f}), {}, {1.f, 1.f},
      frame->backgroundColor, texture, uiViewportSize, identity, TextRenderer::QuadFill::SolidCircle);
   renderer.SubmitDrawCommand(DrawCommand(RenderPass::PostProcess, background));

   // 背景だけを通常合成し、その上の線と光点は発光を加算する。
   const auto matrix = MakeTranslateMatrix({origin.x, origin.y, 0.f});
   auto command = context.textRenderer->QueueQuad(size, matrix, {}, {1.f, 1.f}, {1.f, 1.f, 1.f, 1.f},
      texture, uiViewportSize, identity);
   command.blendMode = BlendMode::kBlendModeAdd;
   renderer.SubmitDrawCommand(DrawCommand(RenderPass::PostProcess, command));

   auto style = frame->captionStyle;
   style.screenAnchor = UIAnchor::BottomRight;
   style.pivot = {0.5f, 1.f};
   renderer.DrawUIText(frame->caption, frame->GetCaptionOffset(), style);
}

void SphereMapRenderer::PrepareTarget(GraphicsDevice& device, DXGI_FORMAT colorFormat) {
   const auto width = frame_.width * kSamplesPerUiPixel;
   const auto height = frame_.height * kSamplesPerUiPixel;

   if (width == width_ && height == height_) return;

   auto& gpu = *device.GetDevice();

   if (!srv_) {
      const D3D12_DESCRIPTOR_HEAP_DESC desc{D3D12_DESCRIPTOR_HEAP_TYPE_RTV, 1, D3D12_DESCRIPTOR_HEAP_FLAG_NONE, 0};

      if (FAILED(gpu.CreateDescriptorHeap(&desc, IID_PPV_ARGS(rtvHeap_.GetAddressOf())))) {
         Logger::Fail("SphereMap: failed to create a target descriptor heap");
      }

      srv_ = device.AllocateSrvDescriptor();

      if (!srv_) {
         Logger::Fail("SphereMap: failed to allocate a shader resource descriptor");
      }
   }

   const auto colorDesc = CD3DX12_RESOURCE_DESC::Tex2D(colorFormat, width, height, 1, 1, 1, 0,
      D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET);
   const auto colorHeap = CD3DX12_HEAP_PROPERTIES(D3D12_HEAP_TYPE_DEFAULT);

   if (FAILED(gpu.CreateCommittedResource(&colorHeap, D3D12_HEAP_FLAG_NONE, &colorDesc,
          D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, nullptr, IID_PPV_ARGS(color_.ReleaseAndGetAddressOf())))) {
      Logger::Fail("SphereMap: failed to create a color target");
   }

   gpu.CreateRenderTargetView(color_.Get(), nullptr, rtvHeap_->GetCPUDescriptorHandleForHeapStart());

   const auto stride = device.GetCbvSrvUavDescriptorSize();
   auto* heap = device.GetSrvHeap();
   const auto cpu = CD3DX12_CPU_DESCRIPTOR_HANDLE(heap->GetCPUDescriptorHandleForHeapStart(), srv_->GetIndex(), stride);
   srvHandle_ = CD3DX12_GPU_DESCRIPTOR_HANDLE(heap->GetGPUDescriptorHandleForHeapStart(), srv_->GetIndex(), stride);
   D3D12_SHADER_RESOURCE_VIEW_DESC view{};
   view.Format = colorFormat;
   view.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
   view.Texture2D.MipLevels = 1;
   // RGBに蓄積した発光をそのまま加算するため、SRVのアルファは1に固定する。
   view.Shader4ComponentMapping = D3D12_ENCODE_SHADER_4_COMPONENT_MAPPING(0, 1, 2,
      D3D12_SHADER_COMPONENT_MAPPING_FORCE_VALUE_1);
   gpu.CreateShaderResourceView(color_.Get(), &view, cpu);
   width_ = width;
   height_ = height;
}

D3D12_GPU_DESCRIPTOR_HANDLE SphereMapRenderer::Render(
   GraphicsDevice& device, const PipelineManager& pipelines, DXGI_FORMAT colorFormat) {
   const auto* pipeline = pipelines.GetPipeline(kPipeline, BlendMode::kBlendModeAdd);
   const auto itemSlot = pipelines.ResolvePipelineRootParameter(kPipeline, "mapitem");

   if (!pipeline || !itemSlot) {
      Logger::Fail("SphereMap: missing graphics pipeline or mapitem constants");
   }

   PrepareTarget(device, colorFormat);
   auto* list = device.GetCommandList();
   const auto toTarget = CD3DX12_RESOURCE_BARRIER::Transition(
      color_.Get(), D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_RENDER_TARGET);
   list->ResourceBarrier(1, &toTarget);

   const auto rtv = rtvHeap_->GetCPUDescriptorHandleForHeapStart();
   const CD3DX12_VIEWPORT viewport(0.f, 0.f, static_cast<float>(width_), static_cast<float>(height_));
   const CD3DX12_RECT scissor(0, 0, width_, height_);
   // 深度で発光を隠すと重なりに球のシルエットが出るため、線と光点を加算する。
   list->OMSetRenderTargets(1, &rtv, FALSE, nullptr);
   list->RSSetViewports(1, &viewport);
   list->RSSetScissorRects(1, &scissor);
   list->ClearRenderTargetView(rtv, kNoEmission.data(), 0, nullptr);
   list->SetGraphicsRootSignature(pipeline->GetRootSignature());
   list->SetPipelineState(pipeline->GetPipelineState());
   list->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);

   const float xToClip = 2.f / static_cast<float>(frame_.width);
   const float yToClip = 2.f / static_cast<float>(frame_.height);

   const auto drawQuad = [&](Vector2 center, Vector2 halfSize, Vector4 sphere, Vector4 color, Vector3 axisX,
                            Vector3 axisY, float intensity, Vector4 arrowAxisZAndScale = {}) {
      const auto rayCenter = (center - frame_.projectionCenter) / frame_.focalLength;
      const auto rayHalfSize = halfSize / frame_.focalLength;
      // 仮想画面の点を補間して、ピクセル単位で球面や矢印の形状との交点を求める。
      const std::array constants{
         center.x * xToClip - 1.f, 1.f - center.y * yToClip, halfSize.x * xToClip, halfSize.y * yToClip,
         rayCenter.x, rayCenter.y, rayHalfSize.x, rayHalfSize.y,
         sphere.x, sphere.y, sphere.z, sphere.w,
         color.x, color.y, color.z, color.w,
         axisX.x, axisX.y, axisX.z, intensity,
         axisY.x, axisY.y, axisY.z, static_cast<float>(kSamplesPerUiPixel),
         frame_.projectionCenter.x, frame_.projectionCenter.y, frame_.apertureRadius, frame_.nearDepth,
         arrowAxisZAndScale.x, arrowAxisZAndScale.y, arrowAxisZAndScale.z, arrowAxisZAndScale.w,
      };
      list->SetGraphicsRoot32BitConstants(*itemSlot, static_cast<UINT>(constants.size()), constants.data(), 0);
      constexpr UINT kQuadVertexCount = 6;
      list->DrawInstanced(kQuadVertexCount, 1, 0, 0);
   };

   const auto mapCenter = frame_.projectionCenter;
   const Vector2 apertureHalfSize{frame_.apertureRadius, frame_.apertureRadius};
   const auto apertureMin = mapCenter - apertureHalfSize;
   const auto apertureMax = mapCenter + apertureHalfSize;
   const Vector2 panelHalfSize{static_cast<float>(frame_.width) * 0.5f, static_cast<float>(frame_.height) * 0.5f};
   drawQuad(panelHalfSize, panelHalfSize, kApertureItem, frame_.apertureColor, {}, {}, 1.f);

   const auto drawProjected = [&](Vector3 center, float radius, float item, Vector4 color, Vector3 axisX, Vector3 axisY,
                                  float intensity, Vector4 arrowAxisZAndScale = {}) {
      if (center.z + radius <= frame_.nearDepth) return;

      auto minimum = apertureMin;
      auto maximum = apertureMax;

      // 手前の面と交わる球は、接線による矩形を使わず円全体で視線との交点を調べる。
      if (center.z - radius > frame_.nearDepth) {
         const float denominator = (center.z - radius) * (center.z + radius);
         const auto horizontal = ProjectSphereAxis(center.x, center.z, radius, denominator);
         const auto vertical = ProjectSphereAxis(center.y, center.z, radius, denominator);
         const auto projectedCenter = mapCenter + Vector2{horizontal.x, vertical.x} * frame_.focalLength;
         const auto halfSize = Vector2{horizontal.y, vertical.y} * frame_.focalLength;
         minimum = {std::max(apertureMin.x, projectedCenter.x - halfSize.x),
            std::max(apertureMin.y, projectedCenter.y - halfSize.y)};
         maximum = {std::min(apertureMax.x, projectedCenter.x + halfSize.x),
            std::min(apertureMax.y, projectedCenter.y + halfSize.y)};
      }

      if (minimum.x >= maximum.x || minimum.y >= maximum.y) return;

      drawQuad((minimum + maximum) * 0.5f, (maximum - minimum) * 0.5f, {center.x, center.y, center.z, item}, color, axisX,
         axisY, intensity, arrowAxisZAndScale);
   };

   for (const auto& sphere : frame_.spheres) {
      drawProjected(sphere.center, sphere.radius, sphere.radius, sphere.color, sphere.axisX, sphere.axisY, sphere.emphasis);
   }

   for (const auto& point : frame_.points) {
      drawQuad(point.center, {point.radius, point.radius}, {}, point.color, {}, {}, point.intensity);
   }

   if (const auto& arrow = frame_.arrow) {
      if (!std::isfinite(arrow->scale) || arrow->scale <= 0.f) {
         Logger::Fail("SphereMap: invalid scale for the 3D arrow");
      }

      if (!std::isfinite(arrow->center.LengthSquared()) || arrow->center.z - arrow->scale <= frame_.nearDepth ||
          !std::isfinite(arrow->axisX.LengthSquared()) || !std::isfinite(arrow->axisY.LengthSquared()) ||
          !std::isfinite(arrow->axisZ.LengthSquared())) {
         Logger::Fail("SphereMap: invalid position or axes for the 3D arrow");
      }

      // 矢印を包む球の投影に描画を絞り、各ピクセルの可視面はシェーダーで決める。
      drawProjected(arrow->center, arrow->scale, kArrowItem, arrow->color, arrow->axisX, arrow->axisY, arrow->intensity,
         {arrow->axisZ.x, arrow->axisZ.y, arrow->axisZ.z, arrow->scale});
   }

   const auto toTexture = CD3DX12_RESOURCE_BARRIER::Transition(
      color_.Get(), D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
   list->ResourceBarrier(1, &toTexture);
   return srvHandle_;
}

} // namespace App
