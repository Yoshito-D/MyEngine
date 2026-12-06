#include "GameEngine/pch.h"
#include "GameEngine/Graphics/PostProcess/Grayscale.h"


namespace GameEngine {

void Grayscale::Apply(D3D12_GPU_DESCRIPTOR_HANDLE inputSrv) {
   if (!GetPipeline() || !GetRootSignature()) return;

   DrawFullscreen(inputSrv, nullptr);
}


}
