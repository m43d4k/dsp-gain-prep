# GainPrep

入力音のレベルを測定し、トラックのゲインを一度だけ調整する VST3 / CLAP プラグイン。Max for Live 版の m4l-GainPrep をもとにしている。

測定後は、手動で変更するか次の測定に成功するまで同じゲインを保つ。モノラルとステレオに対応し、ステレオでは左右に同じゲインを適用する。

## 使い方

1. 測定するトラックに GainPrep を挿し、Target RMS で目標レベルを選ぶ。初期値は −18 dB。
2. 基準にしたい区間を再生し、Measure の `Start` を押す。
3. `Settling`（安定待ち 300 ms）を経て `Measuring`（測定中）に切り替わる。測定に成功すると Gain が更新される。

測定時間は DAW のテンポと拍子に合わせ、5 秒に最も近い 1、2、4、8、… 小節から選ぶ。テンポと拍子のどちらかが不明な場合は 5 秒間測定する。安定待ちの 300 ms は別に加わる。

ピークが高い音では、目標 RMS よりもピークを優先してゲインを決める。出力にリミッターはかからない。無音などで測定が無効になると `Measurement failed` と表示する。失敗時も `Cancel` で中止した場合も Gain は変わらない。

Gain ノブは通常のドラッグで 1 dB 刻み、Shift を押したままドラッグを始めると 0.1 dB 刻みで調整できる。数値をクリックすると直接入力できる。ノブをダブルクリックすると 0 dB に戻る。

測定方法、ゲインの計算式、Bitwig Remote Controls の割り当ては [仕様書](SPEC.md) に記載している。

## ビルドとテスト

以下は macOS で Ninja を使う例。C++20 対応のコンパイラ、CMake 3.24 以上、Ninja、Git を使う。初回の構成時に CMake が JUCE と clap-juce-extensions を取得する。

```sh
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=ON
cmake --build build
```

生成先は以下のとおり。ビルド後の自動インストールは行わない。

- `build/GainPrep_artefacts/Release/VST3/GainPrep.vst3`
- `build/GainPrep_artefacts/Release/CLAP/GainPrep.clap`

DSP、VST3、CLAP の自動テストを実行する。

```sh
ctest --test-dir build --output-on-failure
```
