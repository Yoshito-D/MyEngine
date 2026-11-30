#include "GameEngine/pch.h"
#include "GameEngine/Time/TimerSystem.h"
#include <cstdint>

namespace GameEngine {

TimerSystem::TimerId TimerSystem::SetTimeout(float delaySec, std::function<void()> callback) {
   Timer t{};
   t.id = NextId();

   // 負の遅延は巻き戻しに使わず、次のUpdateで即時発火する0秒へ正規化する。
   t.remaining = (delaySec < 0.0f) ? 0.0f : delaySec;
   t.interval = 0.0f; // 一度きり
   t.repeat = 1;
   t.callback = std::make_shared<std::function<void()>>(std::move(callback));
   Timers().emplace(t.id, std::move(t));
   return t.id;
}

TimerSystem::TimerId TimerSystem::SetInterval(float intervalSec, std::function<void()> callback, std::int32_t repeat) {
   Timer t{};
   t.id = NextId();
   float clamped = (intervalSec < 0.0f) ? 0.0f : intervalSec;
   t.remaining = clamped;
   t.interval = clamped;
   t.repeat = repeat; // -1: 無限
   t.callback = std::make_shared<std::function<void()>>(std::move(callback));
   Timers().emplace(t.id, std::move(t));
   return t.id;
}

void TimerSystem::Clear(TimerId id) {
   Timers().erase(id);
}

void TimerSystem::ClearAll() {
   Timers().clear();
}

void TimerSystem::Pause(TimerId id) {
   auto it = Timers().find(id);

   if (it != Timers().end()) {
      it->second.paused = true;
   }
}

void TimerSystem::Resume(TimerId id) {
   auto it = Timers().find(id);

   if (it != Timers().end()) {
      it->second.paused = false;
   }
}

bool TimerSystem::Exists(TimerId id) {
   return Timers().contains(id);
}

void TimerSystem::Update(float deltaTime) {
   if (Timers().empty()) return;

   // コールバックによる削除・追加・rehashを許可するため、更新開始時のIDだけを走査する。
   // 追加されたタイマーは次のUpdateから進め、再入したUpdateでは時間を二重に消費しない。
   static bool updating = false;

   if (updating) return;

   updating = true;

   // この関数の局所staticにだけ作用するガードなので、型も同じスコープに閉じ込める。
   struct UpdateGuard {
      ~UpdateGuard() { updating = false; }
   } guard;

   std::vector<TimerId> timerIds;
   timerIds.reserve(Timers().size());

   for (const auto& [id, timer] : Timers()) {
      (void)timer;
      timerIds.push_back(id);
   }

   for (const auto id : timerIds) {
      auto it = Timers().find(id);

      if (it == Timers().end()) {
         continue;
      }

      auto& t = it->second;

      if (t.paused) {
         continue;
      }

      float dt = (deltaTime < 0.0f) ? 0.0f : deltaTime;
      t.remaining -= dt;

      if (t.remaining > 0.0f) {
         continue;
      }

      // 回数消費
      if (t.repeat > 0) {
         t.repeat--;
      }

      // 継続または削除
      if (t.interval > 0.0f && (t.repeat != 0)) {
         // 超過時間を捨てず次回へ負債として繰り越し、長時間平均の周期ずれを抑える。
         // 周期継続（オーバー分も次へ繰越）
         t.remaining += t.interval;
      }

      // 実行中に削除されても関数の寿命とmutableキャプチャの状態を保持する。
      auto callback = t.callback;

      if (t.interval <= 0.0f || t.repeat == 0) {
         Timers().erase(it);
      }

      if (callback && *callback) {
         (*callback)();
      }

      // ここから先では、コールバックが無効化し得るiterator/Timer参照を使わない。
   }
}

void TimerSystem::Tick() {
   Update(EngineContext::GetDeltaTime());
}

TimerSystem::TimerId TimerSystem::NextId() {
   // Clear後もIDを再利用せず、古いハンドルが新タイマーを誤って操作しにくくする。
   static TimerId nextId = 1;
   return nextId++;
}

std::unordered_map<TimerSystem::TimerId, TimerSystem::Timer>& TimerSystem::Timers() {
   // インスタンスを持たないAPI全体で同じタイマー集合を共有する。
   static std::unordered_map<TimerId, Timer> timers;
   return timers;
}

} // namespace GameEngine
