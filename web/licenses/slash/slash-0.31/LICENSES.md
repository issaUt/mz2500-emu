# slash の配布条件と出典

slash は [MITライセンス](LICENSE) で公開します。セットアップに組み込んだ mzd88 と MZ-2500 エミュレータのうち、同じ著作権表示（Copyright (c) 2026 issaUt）を持つMITライセンスの部分にも、この共通の許諾文を適用します。

移植元のプログラム、第三者のライブラリ、素材にはそれぞれの利用条件が適用されます。

## 利用者が用意するもの

MZ-2500のROM、BASIC-M25、ALGO、利用者のディスクイメージはセットアップに含まれません。4000h独立起動版は独自の互換IOCSを収録し、BASIC-M25を必要としません。純正IOCSやALGOを取り込んだ媒体は再配布しないでください。従来の4000h版は利用者が用意したBASIC-M25の起動ディスクから作成します。生成した起動ディスクには元の媒体の内容が含まれるため、再配布しないでください。

## 元祖SLANG・FuzzyBASICの移植版

`bin/slang` と `bin/fuzzy` はS-OS版をもとにしたMZ-2500向け移植です。原版の出典については[S-OS関連資料](http://www.retropc.net/ohishi/s-os/misc.htm)を参照してください。原版の利用条件とslash向けに追加した部分の扱いは分けています。原版をMITライセンスで再許諾するものではありません。

## クロスコンパイラとランタイム

開発用のSLANGクロスコンパイラと、上記のMZ-2500上で動く元祖SLANGは別のソフトウェアです。シェルの文字出力にはSLANGクロスコンパイラのランタイムをもとに、IX・IYを保存する変更を加えています。[移植元のライセンスと著作権表示](src/slash/runtime/SLANG_COMPILER_LICENSE.txt)と[変更記録](src/slash/runtime/PROVENANCE.json)を参照してください。ライセンス文書には開発ツール側の依存ライブラリの通知も含まれます。

## サウンド比較用サンプル

`src/sound/assets/crash/CRASH.PCM` はVCSLの実録シンバルから生成したCC0-1.0素材を利用しています。[出典と再生成方法](src/sound/assets/crash/README.md)、[CC0本文](src/sound/assets/crash/LICENSE-CC0.txt) を同梱します。

## sl (Steam Locomotive)

`src/third_party/sl/`はToyoda Masashi氏の[mtoyoda/sl](https://github.com/mtoyoda/sl)から固定コミットで取り込んだ原本です。D51／炭水車の文字絵と車輪・煙の動作をMZ版へ移植しています。[利用条件・著作権表示](src/third_party/sl/LICENSE)を保存し、MZ版実行バイナリにも含めています。MZ版の変更はSLANGへの移植とIOCS／TVRAM描画で、標準D51に対応しています。
