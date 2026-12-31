// What the SNES says beside console/texts.h, in every language the player has.
// The columns are SONIX_LANGUAGES. clang-format off
#pragma once

#include "../sdk/sonix.h"

enum { T_EMPTY, T_EDGES, T_EDGES_NOTE };

static const char *const TEXTS[][SONIX_LANGUAGES_COUNT] __attribute__((unused)) = {
	{"No games. Put your ROMs (.sfc, .smc, .zip) in Games/SNES on the card.", "Нет игр. Положите ROM-ы (.sfc, .smc, .zip) в Games/SNES на карте.", "Keine Spiele. Lege die ROMs (.sfc, .smc, .zip) auf der Karte in Games/SNES.", "Ningún juego. Pon las ROM (.sfc, .smc, .zip) en Games/SNES en la tarjeta.", "Aucun jeu. Placez les ROM (.sfc, .smc, .zip) dans Games/SNES sur la carte.", "Nessun gioco. Metti le ROM (.sfc, .smc, .zip) in Games/SNES sulla scheda.", "Geen spellen. Zet je ROM's (.sfc, .smc, .zip) in Games/SNES op de kaart.", "Brak gier. Umieść ROM-y (.sfc, .smc, .zip) w Games/SNES na karcie.", "Nenhum jogo. Coloque as ROMs (.sfc, .smc, .zip) em Games/SNES no cartão.", "Žádné hry. Vložte ROM (.sfc, .smc, .zip) do Games/SNES na kartě.", "没有游戏。请将 ROM (.sfc, .smc, .zip) 放入存储卡的 Games/SNES。", "ゲームがありません。ROM (.sfc, .smc, .zip) をカードの Games/SNES に入れてください。"},
	{"Edges of the picture", "Края кадра", "Bildränder", "Bordes de la imagen", "Bords de l'image", "Bordi dell'immagine", "Randen van het beeld", "Krawędzie obrazu", "Bordas da imagem", "Okraje obrazu", "画面边缘", "画面の端"},
	{"What a TV hid. Upright, the picture gets a little softer with them.", "То, что прятал телевизор. В вертикальном положении картинка с ними чуть мягче.", "Was der Fernseher verdeckte. Hochkant wird das Bild damit etwas weicher.", "Lo que ocultaba el televisor. En vertical la imagen queda algo más suave.", "Ce que cachait la télé. À la verticale, l'image est un peu plus douce.", "Ciò che il televisore nascondeva. In verticale l'immagine è un po' più morbida.", "Wat de tv verborg. Staand wordt het beeld er iets zachter van.", "To, co ukrywał telewizor. W pionie obraz jest z nimi nieco miększy.", "O que a TV escondia. Na vertical, a imagem fica um pouco mais suave.", "Co televize skrývala. Na výšku je obraz o něco měkčí.", "电视会遮住的部分。竖屏时画面会略微变柔。", "テレビでは隠れていた部分。縦では少しぼやけます。"},
};

#define TR(text) TEXTS[text][sonix_language_index()]
