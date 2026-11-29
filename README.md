# flowmeter

DGTT-015S + ESP32-C3 Super Mini için Wi-Fi ve USB üzerinden aynı arayüz, cihaz üzerinde kalıcı kayıt ve USB bağlıyken PC yedeği.

## hızlı kullanım

- **Wi-Fi:** `FLOWMETER-C3`, parola `flowmeter32`, adres **http://192.168.4.1**.
- **USB:** ESP'yi bilgisayara tak, proje klasöründe **`./local.sh`** çalıştır. Arayüz **http://localhost:8765** adresinde açılır. Wi-Fi bağlantısı gerekmez.
- Dosya adını yazıp **Kayıt al**; bitirince **Durdur**. **İndir** kayıt devam ederken o ana kadar diske işlenen kısmı da alabilir.
- **BOOT'a kısa basış:** kayıt başlatır; ikinci basış durdurur. Telefon ve PC gerekmez. Dosya adı `boot-00000N.txt` olur.
- Kayıt sürerken kartın GPIO8'e bağlı aktif-düşük durum LED'i yanıp söner; hata halinde daha hızlı yanıp söner. Farklı kartta `STATUS_LED_PIN=-1` ile devre dışı bırakılabilir.
- BOOT'u güç verirken veya RST'ye basarken basılı tutmak yükleme moduna sokabilir; kayıt için kart çalışırken kısa bas.

**Kayıtlar** sekmesindeki **Kayıt seç** listesinden kayıt seç: grafik ve üstteki sayısal değerler seçilen örneği gösterir. Grafikte imleci/parmağını gezdirerek o andaki debi, hacim, Hz ve pulse değerini incele; **Canlı** sekmesiyle canlı ölçüme dön. Kayıtlar sekmesine geri gelince seçili dosya ve grafikteki imleç konumu korunur. Sekmelerde sol/sağ ok ve Home/End tuşları da kullanılabilir. Toplam süre, hacim, ortalama ve en yüksek debi aynı grafik alanında gösterilir. Dosya indirme/yükleme veya ayrı grafik penceresi gerekmez.

USB/localhost arayüzü `records` klasörünü otomatik tarar; ESP bağlı olmasa da PC kayıtları incelenebilir. Aynı kaydın yedek sürümleri tek satırda gruplanır: en yeni tam kopya, yoksa canlı yedek, yoksa anlık kopya seçilir. Liste iki saniyede bir yenilenir; büyüyen canlı kaydın grafiği de güncellenir. Wi-Fi arayüzünde liste ESP belleğindeki dosyalardan gelir. PC kayıt uçları: `GET /api/pc/records`, `GET /api/pc/record?key=...`; yalnızca ayarlı yedek klasörünün içindeki TXT/CSV dosyaları okunabilir.

Canlı değerlerde birim değiştirmek için sayıya dokun. Kalibrasyon, dosyalar, saat durumu ve bağlantı bilgisi **Ayarlar** penceresindedir. Aynı isimli kayıtlar farklı numarayla saklanır; otomatik silme/üzerine yazma yoktur.

## bağlantı ve pinler

Sensörün NPN açık kolektör çıkışı kullanılır. Kırmızı → USB VBUS/5V, siyah → GND, beyaz → **`include/config.h` içindeki `PULSE_PIN`**. Sinyal ile **3V3** arasına **3K3** direnç bağlanır; GPIO'yu 5 V'a çekme.

**Güncel kullanıcı seçimi GPIO1 olarak korunmuştur.** Önceki kart şemasındaki GPIO4/D2 anlatımı sabit bir zorunluluk değildir; sensörü seçili pine bağla. BOOT GPIO9'dur; sensörle aynı pin seçilmemelidir. Ayrıntılar [bağlantı rehberinde](docs/baglanti.md).

Katalog başlangıç kalibrasyonu **361 pulse/L**. Hacim = toplam pulse / K; debi = pulse farkı × 60 / (geçen saniye × K). Kalibrasyon kayıt sırasında değiştirilemez. Canlı toplam açılıştan beri, kayıt toplamı dosyanın başlangıcından beridir. Ölçüm aralığı 400–5000 L/sa; sıfır pulse sensör bağlantısını doğrulamaz.

## zaman damgaları

Her veri satırında **`timestamp_utc`** ve **`elapsed_ms`** bulunur:

```text
sample,timestamp_utc,elapsed_ms,pulses,hz,flow_l_min,volume_l
1,2026-11-29T18:25:02.632Z,101,36,356.4356,59.241928,0.099723
```

UTC saati Wi-Fi arayüzü veya USB yardımcısı tarafından bilgisayar/telefon saatiyle eşitlenir; internet gerekmez. Senkron yaklaşık dakikada bir yenilenir. Milisaniye biçimi, milisaniyelik mutlak saat doğruluğu garantisi değildir; kaynak cihaz saati ve bağlantı gecikmesi sonucu etkiler.

Bir kez saat eşitlendikten sonra **ESP enerjili kaldığı sürece**, Wi-Fi'den uzakta BOOT'la başlatılan kayıtta da gerçek saat kullanılabilir. Tam güç kesintisinde ESP'nin yedek pilli takvim saati yoktur. Yeniden senkron olana kadar **UTC alanı boş bırakılır**; geçen süre ve pulse verisi yine kaydedilir. Uydurma tarih yazılmaz. Yeniden başlama/saat değişimleri dosyada açıklama satırlarıyla işaretlenir. `elapsed_ms` güç kesik geçen bilinmeyen aralıkları içermez.

## USB ve PC yedeği

```sh
./local.sh
# Portu elle seçmek için:
./local.sh --port /dev/ttyACM0
# Farklı yerel HTTP portu veya yedek klasörü:
./local.sh --http-port 8766 --backup-dir /tmp/flowmeter-records
```

Python 3 + **pyserial** gerekir. Başlatıcı, sistem Python'unda pyserial yoksa mevcut PlatformIO Python ortamını kullanır. Diğer sistemlerde `python scripts/usb_ui.py --port COM5` ile de açılabilir. Seri portu aynı anda başka bir seri monitör açık tutmamalıdır. USB yardımcısı açılırken DTR/RTS sıralaması kartı resetlemeyecek şekilde uygulanır; mevcut kayıt durumu değiştirilmez.

Yardımcı:

- USB'den canlı veriyi okur; arayüzdeki başlat/durdur, kalibrasyon, dosya listesi ve TXT/ham dosya indirmeyi aynı seri bağlantıdan yapar.
- Kayıt örneklerini **`records/<cihaz-kimliği>/*.live.txt`** içine ekler ve her satırda `fsync` yapar. Eski PC yedeğini kesmez/silmez.
- İlk yeniden bağlantıda mevcut dosyanın `.snapshot-...txt` kopyasını, kayıt durunca ESP'deki dosyanın `.complete-...txt` tam kopyasını alır. Adlar benzersizdir; eski kopya üzerine yazılmaz.
- Kaçan USB örneklerini canlı yedekte açıkça işaretler. Tam dosya ESP'den alınarak uzlaştırılır; kopma anındaki canlı PC kopyasının eksiksiz olduğu varsayılmaz.
- PC diski dolarsa/erişim hatası oluşursa arayüzde hata gösterir. ESP üzerindeki kayıt ayrı görevde devam eder.

PC'ye bağlıyken BOOT ile başlatılan kayıt da yedeklenir; arayüzün açık olması gerekmez, yardımcının çalışması yeterlidir. USB yardımcısı kapansa veya kablo çıksa da **ESP'nin elektriği devam ediyorsa** cihaz kaydı sürer. USB tek güç kaynağıysa kabloyu çekmek cihazı da kapatır.

## kayıt koruması ve sınırlar

- Pulse yakalama ISR'si ve zaman okuması IRAM'dedir. 100 µs'den daha yakın kenarlar reddedilir.
- Canlı yayın hedefi **50 ms**, kalıcı kayıt hedefi **100 ms**. Bunlar gerçek zamanlı garanti değildir; flash işlemleri/görev gecikmeleri olabilir. Gerçek geçen süre her örnekte kaydedilir.
- Kayıt görevi ağ/USB görevlerinden ayrıdır. Her ikili kayıt CRC ile korunur ve her yazımda `fsync` yapılır. Saat eşleştirmeleri de CRC'li günlük girdileridir; mevcut v2 dosyaları okunur.
- Kesinti sonrası tamamlanmış girdiler korunur, yarım/bozuk girdiler atlanır; ham kurtarma dosyası indirilebilir. Yarım kuyruk silinmez; çerçeve sınırına doldurulup devam edilir.
- Açık bırakılmış son kayıt yeniden açılışta otomatik devam eder. Elle durdurulmuş kayıt devam etmez.
- İlk kullanımda yalnızca **tamamen silinmiş/boş olduğu doğrulanan** bölüm otomatik hazırlanır. Okunamayan dolu hafıza otomatik biçimlendirilmez.
- Yazma hatasında hatalı kuyruğa yeni çerçeve eklenmez. Eski dosyalar korunur ve hata gösterilir. Hafıza dolunca otomatik eski kayıt silinmez.
- Yaklaşık **1.800.000 bayt** günlük sınırı vardır; 40 baytlık veri girdileri 10 Hz'de kabaca 75 dakika eder, saat/başlık/diğer kayıtlar bu süreyi azaltır. Düzenli indirip, gereken dosyaları yedekledikten sonra açık onayla sil.

**Sıfır veri kaybı garantisi yoktur.** Ani enerji kesintisinde henüz `fsync` tamamlanmamış son örnek/yazım kaybolabilir. Enerjisiz ESP sıvı akışını sayamaz. Güvenilir mutlak saat için pilli RTC; enerji kesintisinde de kesintisiz ölçüm için uygun yedek besleme gerekir. Flash bellek sonlu yazma ömrüne sahiptir; sürekli uzun süreli kritik ölçümde uygun harici depolama ve güç tasarımı değerlendirilmelidir.

## yükleme ve kontroller

```sh
./scripts/check.sh
pio run
pio device list
pio run --target upload --upload-port /dev/ttyACM0
pio run --target serial-check
```

C3, 4 MB flash, yerel USB CDC, OTA'sız mevcut bölüm tablosu kullanılır. Arayüz firmware'e gömülüdür; **uploadfs yapma**. Normal yükleme kayıt bölümünü silmez; tüm flash'ı silmek veya bölüm tablosunu değiştirmek kayıt kaybına yol açabilir.

Kontroller: ölçüm hesabı; CRC/yarım kuyruk; saat eşikleri ve senkron kaybı; düğme sıçraması/basılı tutma/sayaç taşması; ön yüz birimleri/kayıt; USB indirme/kopma; PC yedeklerinin üzerine yazmama. `tests/ui.cjs` gerçek tarayıcı yerleşim testi değildir; gerçek JS mantığını hafif bir DOM taklidiyle yürütür.

## bağlantı protokolü

Wi-Fi JSON API'si: `GET /api/data`, `GET /api/files`, `POST /api/time` (`utc_ms`), `POST /api/record/start` (`label`, `client_time`), `POST /api/record/stop`, `GET /api/record/download?id=N`, `POST /api/record/delete?id=N` (`confirm=DELETE`), `POST /api/settings` (`pulses_per_liter`). Canlı WebSocket: `ws://192.168.4.1:81/telemetry-ws`. Ham kurtarma: indirme adresine `&raw=1` eklenir.

USB satır protokolü: `@<istek-no> <komut> <urlencoded-form>\n`. Komutlar `hello`, `status`, `clock`, `start`, `stop`, `files`, `download`, `delete`, `calibration`. Cevaplar JSON satırlarıdır; `type` alanı `telemetry`, `sample`, `reply`, `download_begin/chunk/end` olabilir. Eski açılış/health metni JSON kabul edilmez. USB yardımcısı aynı API'yi localhost'ta sunar; kullanıcı arayüzünün kayıt düğmeleri iki bağlantıda da aynıdır.

## geçmiş ve kaynaklar

Bu oturumda `.git` salt okunur olduğundan Git geçmişi `.local-git` içindedir: **`./git-local.sh log --oneline`**. Kısa, küçük harfli İngilizce commitler kullanılır. Kullanıcının GPIO1 seçimi korunmuştur.

Michroma fontu `akutestmap` referansından alınmıştır; lisansı `web/fonts/OFL-Michroma.txt`. [DGTT-015S föyü](https://image.makewebeasy.net/makeweb/0/Z7AdFybgt/Document/DGTT_015S_Specification_2025.pdf?v=202405291424), [Espressif C3 BOOT/GPIO9 açıklaması](https://docs.espressif.com/projects/esptool/en/latest/esp32c3/advanced-topics/boot-mode-selection.html), [LittleFS kalıcılık açıklaması](https://github.com/littlefs-project/littlefs).

## 2026-11-29 doğrulaması

Firmware gerçek ESP32-C3'e yüklendi. Wi-Fi gerektirmeyen localhost/USB bağlantısında saat eşitleme, başlat/durdur ve TXT/ham ikili indirme çalıştı. 470 örneklik USB testinin canlı PC yedeği ile ESP tam kopyasında örnek numaraları ve pulse toplamları eşleşti. Kullanıcı BOOT'a iki basışta LED'in başlayıp durduğunu doğruladı; oluşan dosyanın 28 örneği PC'ye de kopyalandı. Ayrı kontrol kaydı açıkken kullanıcı USB gücünü kesip tekrar verdi: aynı dosya otomatik devam etti, son 1.050 örneğin 1.056 günlük girdisinin CRC'leri doğrulandı ve tam PC yedeği ESP dışa aktarımıyla eşleşti. Takvim saati güç kesintisinden sonra yeniden senkrona kadar boş kaldı. USB yardımcısının yeniden porta bağlanmasında açılış kimliği değişmedi; DTR/RTS kaynaklı istenmeyen reset önlendi.

Bu testlerde sensörden pulse gelmiyordu; gerçek akış doğruluğu/elektriksel parazit doğrulaması yapılmış sayılmaz. Bir başarılı kesinti testi, her olası anda sıfır kayıp garantisi değildir. Kontrol dosyaları ve kullanıcıya ait önceki kayıtlar silinmedi.

Arayüz yüzeyleri ve Ayarlar penceresi saf siyah/beyazdır. Kalibrasyon, saat eşitleme ve dosya işlemleri Ayarlar içinde aynı işlevlerle korunur.
