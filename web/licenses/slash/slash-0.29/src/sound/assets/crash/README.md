# PCM8用クラッシュサンプル

`CRASH.PCM` は実際のシンバル打撃をMSM6258 ADPCMへ変換したもの。Z-MUSICの `@F4`（15.625kHz）、`.o3c#=CRASH.PCM` で使用する。

原録音は [Versilian Community Sample Library](https://github.com/sgossner/VCSL) の `susCymb1_hit_stick_f1.wav`。権利者はVersilian Studios LLC、原録音と派生サンプルのライセンスは **CC0-1.0**。プロジェクトのMITライセンスとは別に `LICENSE-CC0.txt` を同梱する。
固定リビジョン、ダウンロードURL、原録音のSHA256は `SOURCE.json` を参照。

## 再生成

`SOURCE.json` のURLから取得したWAVを用意し、リポジトリのルートで：

```sh
python3 src/sound/prepare_crash_sample.py SOURCE.wav .build/sound/crash-sample
cmp src/sound/assets/crash/CRASH.PCM .build/sound/crash-sample/CRASH.PCM
```

標準ライブラリのみ使用。ステレオ平均、129タップの窓付きsincで15.625kHzへアンチエイリアス変換、最初のピーク比1%の立ち上がりから5ms戻して2秒切り出す。ピークを12bit値900（多重再生の余裕を確保）へ正規化し、最後の100msをフェードする。独立実装のMSM6258エンコーダで下位ニブルから格納する。`CRASH_DECODED.wav` は実際のADPCMを復号した確認用音声。

配布・通常のMZビルドに原録音のダウンロードは不要。MZではPCM自体を読み込まず、同じMMLの打撃をPSG-Cに変換する。
