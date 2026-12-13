# PhoneE++

Sıfırdan yazılan kamera bitirme motoru. Photon, Halide, OpenCV, başka motor yok; yalnız C++17 ve
kameranın verdiği pikseller. Amaç: aşırı işlenmemiş kare, gerçek renk, cilt tonu ve doku.

## Üç aşama

1. **Yakalama**: platform BGRA_8888 kareleri doldurur.
   - iOS: `ios/PhoneEppCapture.mm`, AVFoundation `AVCaptureVideoDataOutput`, `kCVPixelFormatType_32BGRA`,
     kısa burst (1-8 kare).
   - Android: kamera modülü (Camera2/CameraX) kareleri direct `ByteBuffer` olarak verir.
2. **Köprü**: kilitli belleğin adresi, `width`, `height`, `stride` (satır baytı) saf C++'a geçer;
   kopya yok. iOS `CVPixelBufferLockBaseAddress`, Android `GetDirectBufferAddress`.
   `android/phoneepp_jni.cpp` + `app/src/main/java/com/vcam/phoneepp/PhoneEpp.kt`.
3. **İşlem**: `phoneepp.cpp`, `libvcamstack` içinde.
   - `align`: luma piramidi (1/4 → 1/2), SAD araması, ±maxShift piksel.
   - `merge`: karelere kayma uygular, piksel başına 2.5σ aykırı değer atar, ortalar.
   - `finish`: 4x küçük lumada guided filter → taban/detay. Taban: gama + 0.78 highlight knee.
     Detay: yumuşak eşik + sınırlı kazanç. Kroma karanlıkta yumuşatılır. YCbCr cilt aralığında
     ton/detay geri çekilir, renk değişmez. Dinamik aralık uydurmaz.
   - Donanım: CPU döngüleri vektörleştirilebilir yazıldı (NEON/scalar). iOS'ta GPU önizleme tonu
     `ios/PhoneEppShaders.metal` + `previewTone:`; final foto CPU yolunda (guided filter, kroma,
     cilt koruması GPU'da yok).

## Dosyalar

- `phoneepp.h`, `phoneepp.cpp`: platformdan bağımsız çekirdek.
- `android/phoneepp_jni.cpp`: JNI (libvcamstack, app CMakeLists'te).
- `ios/PhoneEppCapture.{h,mm}`, `ios/PhoneEppEngine.{h,mm}`, `ios/PhoneEppShaders.metal`.
- `README.md`.

iOS tarafı Xcode ister, burada (Android/Termux) derlenmez. Android çekirdeği her yerde derlenir:

```sh
clang++ -std=c++17 -O2 -pthread test/test_phoneepp.cpp phoneepp.cpp -o /tmp/test_phoneepp
```

## Durum

- v1.32.0: uygulamada aktif. Ayar panelinde "PhoneE++" anahtarı düz fotoğraf modlarında görünür;
  `ImageSaver` JPEG'i çözer, `PhoneEpp.finish` ile bitirir, Q95 JPEG + EXIF yazar. Gece/PhotoFoto
  ve Vizör kendi hattında, orada devre dışı. Fotoğraf tek kare bitirilir; `merge` Vcam akışına
  bağlı değil.
- iOS: AVFoundation ve Metal köprüleri dosya olarak var; imzalama/derleme macOS'ta yapılır.
- Sonraki: burst birleştirmeyi Vcam'e bağlamak (14.2), NEON/GPU (14.4).

## Kural

Yalnız kendi kodumuz. Samsung/Apple örnek kodu kopyalanmaz; API'ler (AVFoundation, CoreVideo,
Metal, JNI) kullanılır.
