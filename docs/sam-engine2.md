# Sam Engine 2

Vcam'in kendi fotoğraf bitirme motoru. Amaç: Gece ve PhotoFoto fotoğrafında vizörde görünen
ortamı, gerçek hayattaki renkleri, cilt tonunu ve ince dokuyu koruyarak kaliteli bir kare
sunmak; aşırı işlenmiş görüntüden kaçınmak. Motor dinamik aralık uydurmaz, burst'ün getirdiği
aralığı bozmadan bitirir.

Adımlar `ROADMAP.md` Faz 12.7'de. Ayarlarda "Sam Engine 2" anahtarı (varsayılan kapalı),
yalnız Gece/PhotoFoto'da görünür.

## Yer

- `app/src/main/cpp/samengine2.h`, `samengine2.cpp`, `samengine2_jni.cpp`; `libvcamstack`
  içinde derlenir (CMake `app/src/main/cpp/CMakeLists.txt`). `std::thread` ile satır bantları.
- `photon-core/src/main/java/com/vcam/photon/SamEngine2.java`: JNI köprüsü, `VERSION`.
- `photon-core/src/main/java/com/vcam/photon/PhotonEngine.java`: `Burst.samEngine2`,
  `beforeEncode` son adımı, `samEngine2Report()`.
- `app/src/main/java/app/grapheneos/camera/capturer/NightCapturer.kt`: anahtarı ve EXIF'i taşır;
  `app/src/main/java/app/grapheneos/camera/CamConfig.kt` `SAM_ENGINE2`.

İşlem sırası bir fotoğrafta: Photon HDRX render → `ViewfinderColour` (VcamPlus) → `SamTone`
(Sam Engine) → `SamEngine2` → JPEG. Yani girdi 8 bit sRGB RGBA_8888 tamponudur; motor çıktıyı
yerinde yazar, alpha'ya dokunmaz.

## Hat

1. Luma ve kroma 4x küçültülür (blok ortalaması).
2. Küçük lumaya guided filter (yarıçap ~ kısa kenar/128, eps 24) uygulanır: taban (ton) ve
   detay (doku) ayrılır. Kenarda taban görüntüyü izler, düz alanda ortalar.
3. Taban: gama `1/(1+0.22·güç)` ile gölge kalkar; 0.78 üstünde `v/(1+0.45·güç·v)` yumuşak
   highlight knee vardır; sert kenar, bant ya da renk kayması oluşmaz.
4. Detay: `|d|/(|d|+1.5)` yumuşak eşik gürültüyü büyütmez, kazanç `1+0.50·güç`, ±60 seviye
   sınırı halo engeller.
5. Kroma: karanlıkta (`Y<90`) daha çok, aydınlıkta az yumuşatma (küçük planda box filter).
6. Cilt koruması: YCbCr aralığı (`Cr 135-178`, `Cb 72-130`, `Y>40`). Ciltte ton ve detay
   değişimi geri çekilir (`toneBlend 0.65`, detay ×0.75), kroma hiç değiştirilmez. Böylece yüz
   soluklaşmaz, turunculaşmaz, leke almaz.
7. Çıkış YCbCr'den RGB'ye döner, kanallar 0-255'e kırpılır.

Güç `SamEngine2.STRENGTH = 60` (yüzde). Sabit; ayar panelindeki anahtar açar/kapatır.

## Ölçüm

- Rapor log'a ve EXIF açıklamasına yazılır: `SamEngine2=v1 strength 60, skin N/1000, N ms`.
  Software alanı: "Vcam Sam2 1", VcamPlus ile "VcamPlus Sam2 1".
- 12 MP karede beklenen süre ~100 ms (Termux sentetik 640x480: 5 ms, 12 MP ~20 katı).
- A/B: aynı sahne, aynı pozlama, anahtar açık/kapalı. Cilt, ters ışık, sıcak lamba ve loş
  sahnelerde bakılacak: cilt tonu, gölge temizliği, doku, haleler, highlight geçişi.

## Kural

Yalnız kendi kodumuz. Samsung Kamera'nın kodu kopyalanmaz (bkz. `docs/sam-engine.md`).
Samsung fotoğrafı hedeftir; ölçüm siyah kutu karşılaştırmasıyla yapılır.
