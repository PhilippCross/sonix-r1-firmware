// What the NES says beside console/texts.h, in every language the player has.
// The columns are SONIX_LANGUAGES. clang-format off
#pragma once

#include "../sdk/sonix.h"

enum { T_EMPTY, T_EDGES, T_EDGES_NOTE, T_STANDARD, T_GUN };

static const char *const TEXTS[][SONIX_LANGUAGES_COUNT] __attribute__((unused)) = {
	{"No games. Put your ROMs (.nes, .zip) in Games/NES on the card.", "Нет игр. Положите ROM-ы (.nes, .zip) в Games/NES на карте.", "Keine Spiele. Lege die ROMs (.nes, .zip) auf der Karte in Games/NES.", "Ningún juego. Pon las ROM (.nes, .zip) en Games/NES en la tarjeta.", "Aucun jeu. Placez les ROM (.nes, .zip) dans Games/NES sur la carte.", "Nessun gioco. Metti le ROM (.nes, .zip) in Games/NES sulla scheda.", "Geen spellen. Zet je ROM's (.nes, .zip) in Games/NES op de kaart.", "Brak gier. Umieść ROM-y (.nes, .zip) w Games/NES na karcie.", "Nenhum jogo. Coloque as ROMs (.nes, .zip) em Games/NES no cartão.", "Žádné hry. Vložte ROM (.nes, .zip) do Games/NES na kartě.", "没有游戏。请将 ROM (.nes, .zip) 放入存储卡的 Games/NES。", "ゲームがありません。ROM (.nes, .zip) をカードの Games/NES に入れてください。"},
	{"Edges of the picture", "Края кадра", "Bildränder", "Bordes de la imagen", "Bords de l'image", "Bordi dell'immagine", "Randen van het beeld", "Krawędzie obrazu", "Bordas da imagem", "Okraje obrazu", "画面边缘", "画面の端"},
	{"What a TV hid. Upright, the picture gets a little softer with them.", "То, что прятал телевизор. В вертикальном положении картинка с ними чуть мягче.", "Was der Fernseher verdeckte. Hochkant wird das Bild damit etwas weicher.", "Lo que ocultaba el televisor. En vertical la imagen queda algo más suave.", "Ce que cachait la télé. À la verticale, l'image est un peu plus douce.", "Ciò che il televisore nascondeva. In verticale l'immagine è un po' più morbida.", "Wat de tv verborg. Staand wordt het beeld er iets zachter van.", "To, co ukrywał telewizor. W pionie obraz jest z nimi nieco miększy.", "O que a TV escondia. Na vertical, a imagem fica um pouco mais suave.", "Co televize skrývala. Na výšku je obraz o něco měkčí.", "电视会遮住的部分。竖屏时画面会略微变柔。", "テレビでは隠れていた部分。縦では少しぼやけます。"},
	{"Standard", "Стандартная", "Standard", "Estándar", "Standard", "Standard", "Standaard", "Standardowa", "Padrão", "Standardní", "标准", "標準"},
	{"A light gun game: shoot by touching the picture", "Игра для светового пистолета: стреляйте, касаясь картинки", "Lichtpistolenspiel: Tippe zum Schießen auf das Bild", "Juego de pistola: dispara tocando la imagen", "Jeu au pistolet : touchez l'image pour tirer", "Gioco con pistola: tocca l'immagine per sparare", "Lichtpistoolspel: tik op het beeld om te schieten", "Gra na pistolet: strzelaj, dotykając obrazu", "Jogo de pistola: atire tocando na imagem", "Hra pro světelnou pistoli: střílejte dotykem na obraz", "光枪游戏：触摸画面即可射击", "光線銃ゲーム：画面をタッチして撃ちます"},
};

#define TR(text) TEXTS[text][sonix_language_index()]
