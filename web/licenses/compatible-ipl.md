# 互換IPL ROM

IPL_COMPAT.ROMはクリーンルーム方式によるMZ-2500向け互換IPLです。独自実装部分はエミュレータ本体のMITライセンスに従います。

数値演算部分にはZeda/z80float（aa2016d6c08e13a88cae386f754fd4dc2f50b4a9）のf32/commonに由来するApache-2.0の実装を含みます。

Copyright Zeda A.K. Thomas and contributors.

MZ-2500向けに、非自己書換え化、Pasmo構文、固定ROM配置と作業領域の調整、不要部分の除去などを変更しています。Apache License 2.0の全文は[z80float-Apache-2.0.txt](z80float-Apache-2.0.txt)です。第三者部分の条件は独自部分のMIT表記に置き換わりません。
