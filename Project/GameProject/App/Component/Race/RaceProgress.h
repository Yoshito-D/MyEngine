#pragma once
#include <algorithm>
#include <cstddef>
#include <vector>

namespace App {
/// @brief 描画や音声に依存せず、走行時間と同じフレームのゲート通過を判定する。
class RaceProgress {
public:
   /// @brief レース進行状態
   enum class State {
      Waiting,
      Intro,
      Countdown,
      Running,
      Finished,
   };

   /// @brief 物理判定の順序に依存しないよう、フレーム中の通過をまとめる。
   struct GateEvents {
      bool start = false;
      bool finish = false;
      bool startFinish = false;
      bool startExit = false;
      std::vector<size_t> checkpoints;
   };

   /// @brief 走行中の経過時間を秒単位で加算する。
   void Advance(float seconds) { elapsed_ += seconds; }

   /// @brief 走行時間を秒単位で返す。
   float Elapsed() const { return elapsed_; }

   /// @brief 次に必要なチェックポイント番号を返す。
   size_t NextCheckpoint() const { return next_; }

   /// @brief 現在のフレームに属するゲート通知の蓄積先を返す。
   GateEvents& Events() { return events_; }

   /// @brief ゲート通知を一度だけ消費して推奨する次の状態を返す。計時開始とゴールは別フレームとする。
   State Consume(State previous, size_t required) {
      auto result = previous;
      if (previous == State::Waiting && (events_.start || events_.startFinish)) {
         result = State::Running;
      } else if (previous == State::Running) {
         std::ranges::sort(events_.checkpoints);
         for (auto index : events_.checkpoints) {
            if (index == next_ && index < required) ++next_;
         }
         exited_ = exited_ || events_.startExit;
         if (next_ >= required && (events_.finish || (events_.startFinish && exited_))) result = State::Finished;
      }
      events_ = {};
      return result;
   }

private:
   GateEvents events_;
   float elapsed_ = 0.0f;
   size_t next_ = 0;
   bool exited_ = false;
};
} // namespace App
