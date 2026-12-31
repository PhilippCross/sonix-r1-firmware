// What the metronome says, in every language the player has.
// The columns are SONIX_LANGUAGES. clang-format off
#pragma once

#include "../sdk/sonix.h"

enum { T_NAME, T_TAP, T_BPM, T_PLAYING };

static const char *const TEXTS[][SONIX_LANGUAGES_COUNT] = {
	{"Metronome", "Метроном", "Metronom", "Metrónomo", "Métronome", "Metronomo", "Metronoom", "Metronom", "Metrônomo", "Metronom", "节拍器", "メトロノーム"},
	{"Tap", "Отстучать", "Tap", "Tap", "Tap", "Tap", "Tik", "Stuknij", "Toque", "Ťuknout", "轻点", "タップテンポ"},
	{"BPM", "уд/мин", "BPM", "BPM", "BPM", "BPM", "BPM", "BPM", "BPM", "BPM", "BPM", "BPM"},
	{"Stop what is playing first to use the metronome.", "Сначала остановите воспроизведение, чтобы включить метроном.", "Zuerst die Wiedergabe anhalten, um das Metronom zu verwenden.", "Detén antes la reproducción para usar el metrónomo.", "Arrêtez d'abord la lecture pour utiliser le métronome.", "Ferma prima la riproduzione per usare il metronomo.", "Stop eerst het afspelen om de metronoom te gebruiken.", "Najpierw zatrzymaj odtwarzanie, aby użyć metronomu.", "Pare a reprodução primeiro para usar o metrônomo.", "Pro použití metronomu nejdřív zastavte přehrávání.", "请先停止播放，再使用节拍器。", "メトロノームを使うには、先に再生を停止してください。"},
};

#define T(text) TEXTS[text][sonix_language_index()]
