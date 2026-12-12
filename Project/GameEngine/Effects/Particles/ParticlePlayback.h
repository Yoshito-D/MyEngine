#pragma once

#include <cmath>

namespace GameEngine {
/// @brief 描画に依存しない再生時間、放出率の端数、終了状態を管理する。
class ParticlePlayback {
public:
   /// @brief 端数と時刻をリセットして再生を始める。
   void Play() {
      *this = {};
      state_ = State::Playing;
   }

   /// @brief 手動停止し、自然終了の通知も解除する。
   void Stop() { *this = {}; }

   /// @brief 再生時だけ時間の進行を一時停止する。
   void Pause() {
      if (state_ == State::Playing) state_ = State::Paused;
   }

   /// @brief 一時停止中に限り再生を再開する。
   void Resume() {
      if (state_ == State::Paused) state_ = State::Playing;
   }

   /// @brief 一時停止を含む再生中かを返す。
   bool IsPlaying() const { return state_ == State::Playing || state_ == State::Paused; }

   /// @brief 時間を進めてよいかを返す。
   bool IsRunning() const { return state_ == State::Playing; }

   /// @brief 停止または再生し直すまで自然終了を記憶する。
   bool IsFinished() const { return state_ == State::Finished; }

   /// @brief 有効な再生時間を秒で加算する。
   void Advance(float seconds) {
      if (IsRunning()) elapsed_ += seconds;
   }

   /// @brief 再生開始からの経過秒数を返す。
   float Elapsed() const { return elapsed_; }

   /// @brief 放出期間中かを返す。ループ時に終了時刻は設けない。
   bool CanEmit(bool loop, float duration) const { return IsRunning() && (loop || elapsed_ < duration); }

   /// @brief 非ループ放出が終わり、最後の粒子と軌跡も消えた瞬間だけ真を返す。
   bool FinishIfDrained(bool loop, float duration, bool drained) {
      if (!IsRunning() || loop || elapsed_ < duration || !drained) return false;
      state_ = State::Finished;
      return true;
   }

   /// @brief 時間と距離による放出数を別々に積算し、フレーム間でそれぞれの端数を引き継ぐ。
   double Count(double timeAmount, double distanceAmount) {
      double byTime = 0, byDistance = 0;
      timeFraction_ = std::modf(timeFraction_ + timeAmount, &byTime);
      distanceFraction_ = std::modf(distanceFraction_ + distanceAmount, &byDistance);
      return byTime + byDistance;
   }

private:
   enum class State {
      Stopped,
      Playing,
      Paused,
      Finished
   };
   State state_ = State::Stopped;
   float elapsed_ = 0;
   double timeFraction_ = 0;
   double distanceFraction_ = 0;
};
} // namespace GameEngine
