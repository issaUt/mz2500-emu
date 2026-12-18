# ライセンスと外部依存

## 本リポジトリの自作部分

本リポジトリのMMLコンパイラ、Ruby処理、MZ用ソース、ビルド補助、試験、今回追加した短いサンプルはMITで提供する方針に従い、ルートLICENSEへ既存プロジェクトのMIT本文・著作権表示を配置しました。
既存のsrc/host/LICENSE.txtとSPDX表示はそのまま保持します。外部依存の条件まで変更するものではありません。
公開候補のファイル別の出典と扱いはLICENSE_INVENTORY.jsonを参照してください。

## ymfm（別途取得する音源コア）

BSD-3-Clause。ソース本体は候補へ同梱しません。固定版はsrc/host/ymfm.lock.json。
通知はsrc/host/YMFM_LICENSE.txt。音源コアを組み込む実行ファイルを配布する場合はこの通知を添付します。
https://github.com/aaronsgiles/ymfm/blob/81aec25ccbb98f4873a255f7551ac4dadac59b4a/LICENSE

## SLASH SDKとクロスコンパイラ（外部ビルド入力）

DEPENDENCIES.jsonで実際に使用した入力を固定しています。SDK・コンパイラ・アセンブラの実行ファイルはこのソース候補へ同梱していません。
新版にはSLANGのMITランタイムから派生したsrc/compiler/runtime/mmlc_print.asmを含みます。
元の著作権・許諾文をsrc/compiler/SLANG_LICENSE.txtへ保持しています。
SLANGクロスコンパイラの現在のLICENSEはMIT（H.O SOFT / OGINO Hiroshi and contributors）。コンパイラの版とランタイム入力は別々にハッシュを記録しています。
MZ実行ファイルにはSDK/ランタイムの命令が組み込まれるので、MMLCバイナリ配布時はそれらの出典・通知も添える必要があります。
SLASH側で過去に監査されたGPL表記のIOCSアダプタは、移植版Z80AS等の別経路にあります。
今回のMMLCが参照するbootstrap/system4000/IOCS_TRY.LIBとは別の入力です。
GPLと記載された別アダプタへ置換したり、そちらの通知を削除したりする処理は行っていません。
この整理はSLASH全体や別アプリの再ライセンスを意味しません。

## 収録しないもの

Windows GUI、既存曲、PCM、ROM、私有HDD/ステート、個人用設定、過去素材の大半は初回候補から除外。
公開サンプルは自作の短い音階、打楽器とループの確認入力です。Z-MUSIC形式の全互換や元製品の同梱を意味しません。

ライセンス本文の参考：https://opensource.org/license/mit

最新SLANG環境ではruntime/libfloat.asmがApache-2.0の例外であることを確認。
現行のSLANG_LICENSE.txtとSLANG_APACHE_2_0.txtを保持し、外部実装へ一律MITを適用しません。
