# WSL版のビルドと起動

Ubuntu on WSLのシェルで実行します。ウィンドウを表示するにはWSLgなどのGUI環境が必要です。ビルドとテストにROMやディスクイメージは不要です。

```sh
sudo apt update
sudo apt install build-essential cmake libsdl2-dev
```

ソースを展開したディレクトリで実行してください。

```sh
cmake -S . -B build/sdl -DMZ2500_BUILD_SDL=ON -DMZ2500_PICO_SOURCE=vendor/pico -DCMAKE_BUILD_TYPE=Release
cmake --build build/sdl --parallel
ctest --test-dir build/sdl --output-on-failure
```

`roms` ディレクトリを作り、利用者が用意した `IPL.ROM` と `KANJI.ROM` を置きます。HDDを使う場合は `SASI.ROM` も置きます。辞書機能を使うときは `DICT.ROM` を `roms` 内の `IPL.ROM` と同じ場所に置きます。

```sh
sh ./run.sh
sh ./run.sh --fd1 /path/to/boot.d88
MZ2500_HDD_IMAGE=/path/to/system.hdd sh ./run.sh
```

メディアの交換には各ドライブのメニューを使います。IPLから起動し直すには **FILE → IPL Reset** またはステータスバーの **IPL** を押します。HDDのマウントと書き込み保護は、実行ファイルの隣に作られる `mz2500-sdl.ini` に保存されます。

PICO FILE／MIDIの利用には対応する外部ヘルパーが必要です。ヘルパーを別途用意した場合は、`MZ2500_FILE_HELPER`／`MZ2500_MIDI_HELPER` に実行ファイルのパスを指定できます。
