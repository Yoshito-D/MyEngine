#include "GameEngine/pch.h"
#include "GameEngine/Graphics/PostProcess/LinearToSRGB.h"


namespace GameEngine {

void LinearToSRGB::Apply(D3D12_GPU_DESCRIPTOR_HANDLE inputSrv) {
   if (!GetPipeline() || !GetRootSignature()) return;

   DrawFullscreen(inputSrv, nullptr);
}


}
