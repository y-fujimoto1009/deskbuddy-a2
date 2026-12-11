# DeskBuddy A2
手足のついた小さな卓上ディスプレイです。USB-Cにつなぐと、まばたきをしたり、目を動かしたりします。声なしのA2基板用です。

![ケースの組立イメージ](case/assembly-preview.png)

## キットを組み立てる
1. A2基板、XIAO ESP32C3、1.54インチ ST7789V液晶（240×240、フォントICなしの8端子版）、1×8メスソケット、液晶用L字ピン、ケース6点、M3×6ねじ4本を用意します。
2. USBを抜き、XIAOのUSB-Cを基板の「REAR USB-C」に、D0を「1」に合わせます。XIAOを基板に載せて側面14端子を直接はんだ付けし、隣り合う端子にはんだがつながっていないか確認します。C1・C2は予備パッドです。
3. 基板のJ1にソケットを付けます。液晶のピンを下表と照合し、画面がケースの正面を向くように差します。VCCとBLKが3.3 V対応の液晶を使用してください。
4. [ケースの組立手順](case/README.md)に従い、背面から基板を入れ、ふたを固定します。

## 液晶の端子


番号はキャリアのJ1端子です。現物は番号と向きを端子名で照合してください。キャリア実装前は、USBを抜いた状態で同じ割り当てをジャンパ線で試せます。

| J1の端子 | LCDの印字 | XIAO ESP32C3 |
| --- | --- | --- |
| 1 | GND | GND |
| 2 | VCC | 3V3 |
| 3 | SCL | D2 / GPIO4（SPIクロック） |
| 4 | SDA | D10 / GPIO10（SPIのMOSI） |
| 5 | RES | D3 / GPIO5 |
| 6 | DC | D1 / GPIO3 |
| 7 | CS | D4 / GPIO6 |
| 8 | BLK | 3V3（BLKが3.3 V対応の液晶） |


## 完成品の使い方と書き込み
書き込み済みの本体はUSB-Cで給電します。表情だけの版はWi-Fi設定なしで動きます。

Arduino IDEでボード「XIAO_ESP32C3」（Espressifのesp32）を選び、Adafruit ST7735 and ST7789 Library、Adafruit GFX Library、Adafruit BusIOをインストールします。[表情のスケッチ](firmware/DeskBuddy/DeskBuddy.ino)を開いてUSBから書き込みます。

[時計・天気付きの声なし版](firmware/ClockWeather/ClockWeather.ino)を使う場合はArduinoJson 7も追加し、スケッチ冒頭のWi-Fi設定を手元で変更します。初期の天気表示地点は大阪市です。設定を入れたスケッチは手元に保管してください。

## 設計データ
[回路図PDF](hardware/DeskBuddy_A2.pdf) ／ [KiCad基板・回路図](hardware) ／ [ガーバーZIP](hardware/DeskBuddy_A2_JLCPCB.zip) ／ [ケースSTL](case/stl)

設計記録ではERC・DRC・未配線・回路図との差分は各0件です。今回の公開時点で、液晶の現物照合、ケースの試し刷りと嵌合、販売分の実機試験は未確認です。
