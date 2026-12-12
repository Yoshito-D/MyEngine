#pragma once

namespace GameEngine {
class Audio;
}

namespace App::GameAudioSettings {
/// @brief 全体・BGM・SE音量を読み込む。ファイルがない場合は現在の音量を保つ。
/// @details ポーズ画面を持たないタイトルの音声にも反映するため、シーン読込前に呼び出す。
/// @param audio 読み込んだ0～1の音量を適用する音声サービス。
/// @note 初回起動では既定値を使い、既存ファイルの読み込みに失敗した場合はログを記録して例外にする。
void Load(GameEngine::Audio& audio);
/// @brief 全体・BGM・SEの設定音量を一時ファイル経由で保存する。BGMの一時的な減衰率は保存しない。
/// @param audio 設定した0～1の音量を取得する音声サービス。
/// @return 保存先の置換まで成功した場合はtrue。失敗時は既存のファイルを保持する。
bool Save(const GameEngine::Audio& audio);

/// @brief ゲーム内効果音と操作音に共通の音量を適用する。
void SetSoundEffectVolume(GameEngine::Audio& audio, float volume);
} // namespace App::GameAudioSettings
