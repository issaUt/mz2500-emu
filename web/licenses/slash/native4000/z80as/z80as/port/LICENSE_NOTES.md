# Z80AS移植版のライセンス通知

上流: https://github.com/Laci1953/Z80AS
取得コミットはUPSTREAM_COMMITに固定する。

上流ルートのLICENSEはMIT License、Copyright (c) 2022 ladislau szilagyi。
一方、SOURCES/z80as1.as、cpmio.as、alloc.as、macros.as等にはHector PerazaらのGPL v2またはそれ以降の通知がある。ルートのMIT表示だけを根拠に、これらの通知を削除したり全体をMITのみと扱ったりしない。

本配布は、ソース内のGPL-2.0-or-later条件を満たす形で扱い、原著作権・免責・ライセンス通知を保持する。COPYINGにGPL v2全文を同梱し、上流ソース、移植部、ビルド生成スクリプトと固定コミット情報を配布する。元のMIT LICENSEも上流ソースの中にそのまま同梱する。

slash向けNATIVE.ASM等の移植コードはGPL-2.0-or-laterで提供する。これは独立した外部アプリであり、slashシェル本体を変更・リンクして組み込むものではない。

上流ソース自体は変更せず、prepare.pyでビルド時に方言・セクション・OS依存部分を変換する。cpmio.asとgenobj.asは移植版にはリンクせず、NATIVE.ASMのIOCS入出力と絶対OBJ生成へ置き換える。
