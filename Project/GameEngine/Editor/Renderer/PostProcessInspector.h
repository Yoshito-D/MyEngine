#pragma once

#ifdef USE_IMGUI
namespace GameEngine {
class PostProcess;
class AntiAliasing;
class Bloom;
class BoxFilter;
class ChromaticAberration;
class Dissolve;
class GaussFilter;
class Grayscale;
class LinearToSRGB;
class Outline;
class Pixelation;
class RadialBlur;
class ShockWave;
class SpeedLine;
class Vignette;
class WhiteNoise;

/// @brief 描画エフェクトに対応する編集UIを表示する。
class PostProcessInspector final {
public:
   /// @brief 対応する型の設定を表示し、操作をエフェクトに適用する。
   /// @param effect 現在編集中のエフェクト。
   static void Draw(PostProcess& effect);

private:
   static void DrawSettings(AntiAliasing& effect);
   static void DrawSettings(Bloom& effect);
   static void DrawSettings(BoxFilter& effect);
   static void DrawSettings(ChromaticAberration& effect);
   static void DrawSettings(Dissolve& effect);
   static void DrawSettings(GaussFilter& effect);
   static void DrawSettings(Grayscale& effect);
   static void DrawSettings(LinearToSRGB& effect);
   static void DrawSettings(Outline& effect);
   static void DrawSettings(Pixelation& effect);
   static void DrawSettings(RadialBlur& effect);
   static void DrawSettings(ShockWave& effect);
   static void DrawSettings(SpeedLine& effect);
   static void DrawSettings(Vignette& effect);
   static void DrawSettings(WhiteNoise& effect);
};

} // namespace GameEngine
#endif
