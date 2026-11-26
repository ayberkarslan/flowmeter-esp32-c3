# flowmeter

DGTT-015S + ESP32-C3 Super Mini: Wi-Fi erişim noktası, cihaz içine gömülü Türkçe telemetri arayüzü ve indirilebilir TXT test kaydı.

`akutestmap` projesindeki siyah/beyaz görünüm, Michroma fontu, durum göstergeleri, telemetri kutuları ve `/api/data` sorgulama düzeni örnek alındı. Burada sunucu doğrudan ESP'de çalışır; bilgisayar, Node.js, internet, harita ve USB seri köprüsü gerekmez. Eski projenin GPS paket ayrıştırıcısı bu sensöre uygun değildir. Aynı endpoint adı kullanılır; yanıt alanları debimetre içindir.

## bağlantı

Kullanıcının elindeki **3K3 (3,3 kΩ) direnç uygundur**. Ayrıntılar: [bağlantı rehberi](docs/baglanti.md).

| DGTT-015S / parça | ESP32-C3 Super Mini |
| --- | --- |
| Kırmızı, sensör besleme + | USB'den gelen 5V pini |
| Siyah, sensör besleme − | GND |
| Beyaz, NPN pulse çıkışı | GPIO4 / D2 (paylaşılan şemada sağdaki 4. pin) |
| 3K3 direncin bir ucu | GPIO4, beyaz kablo ile aynı nokta |
| 3K3 direncin diğer ucu | 3V3 |

ESP'yi USB ile besle. Kartın 5V pininin USB VBUS sağladığını kart üzerindeki etiketten/ölçümden doğrula. Pinleri kartın fiziksel sırasına göre sayma. Bu bağlantı standart kırmızı/siyah/beyaz kablolu NPN açık kolektör sürüm içindir. Beyaz hatta başka cihazdan 5/12/24 V pull-up bağlı olmamalı. GPIO'ya 5 V verme.

## yükleme

PlatformIO kurulu bir terminalde:

```sh
cd /home/ayberk/Projects/flowmeter
pio run
pio device list
pio run --target upload --upload-port /dev/ttyACM0
```

Portu kendi kartına göre değiştir. Kart görünmüyorsa BOOT basılıyken USB'ye tak, BOOT'u bırak ve tekrar yükle. Yükleme sonrası gerekirse RESET'e bas. Kart bu çalışma sırasında USB üzerinden algılandı ve firmware yüklemesi flash hash doğrulamasıyla tamamlandı. Seri tanılamada AP başlatma başarılı, mod AP, IP `192.168.4.1` olarak doğrulandı. Gerçek sensör ölçümü ayrıca test edilmelidir.

C3 için `esp32-c3-devkitm-1` derleme profili, 4 MB flash ve yerel USB CDC ayarları kullanılır. Super Mini kartında 4 MB flash bulunduğunu doğrula. Arayüz sıkıştırılarak firmware'e gömülür; **uploadfs gerekmez**. Bölüm tablosu OTA içermez. Bölüm tablosunu değiştirmek veya tüm flash'ı silmek mevcut kayıtları kaybettirebilir.

## kullanım

1. Wi-Fi: **FLOWMETER-C3**, parola: **flowmeter32**.
2. Tarayıcı: **http://192.168.4.1**. Telefon “internet yok” derse bu ağda kal. Otomatik açılan portal yerine tam tarayıcıdan açmak indirmede daha güvenilirdir.
3. İlk açılışta **KAYIT ALANINI OLUŞTUR**. Bu açık onayla hafızayı biçimlendirir; otomatik biçimlendirme yapılmaz.
4. İsteğe bağlı test adını yaz, **KAYIT BAŞLAT**.
5. **KAYDI DURDUR**, ardından **KAYDI İNDİR · TXT**.
6. Dosyayı indirdikten sonra **KAYDI SİL** ile bir sonraki teste hazırlan.

Aynı anda bir kayıt saklanır; yeni test eskisinin üzerine yazmaz. Tüm bağlı cihazlar aynı kayıt durumunu görür. Tarayıcı kapanması veya Wi-Fi kopması kaydı durdurmaz. Güç kesildiğinde kayıt durur; yeniden açılışta otomatik devam etmez. Dosya her örnekte flush edilir; ani güç kesilmesinde son yazımın veya dosya sistemi işleminin tamamlanması garanti değildir. Daha önce kaydedilen dosya açılışta indirmeye sunulur. Hafıza sınırına (1.800.000 bayt) ulaşıldığında kayıt otomatik durur. Yazma hatası arayüzde gösterilir.

Örnekleme yaklaşık 1 saniyedir; durdurmada kalan kısa aralık da yazılır. HTTP indirmesi sırasında canlı ekran güncellemesi gecikebilir; ISR pulse saymaya devam eder. Firmware'in fiziksel donanımda sinyal/gürültü ve Wi-Fi yükü altında ölçüm testi ayrıca yapılmalıdır.

## ölçüm ve kayıt

Katalog başlangıç değeri **K = 361 pulse/L**. Kalibrasyon arayüzden değiştirilebilir ve NVS'ye saklanır. Kayıt sırasında değiştirilemez.

- Debi (L/dk) = pulse farkı × 60 / (geçen saniye × K).
- Hacim (L) = toplam pulse / K.
- Katalog çalışma aralığı 400–5000 L/sa; dışındaki değerlerde arayüz uyarır. Sıfır pulse, sensörün bağlı olduğunu doğrulamaz.
- Canlı toplam açılıştan beri, dosyadaki toplam ise yalnızca o test içindir. K faktörü değiştirilince canlı toplam yeni K ile yeniden hesaplanır.
- FALLING kenarı sayılır. 100 µs'den kısa kenar aralıkları parazit filtresiyle reddedilir. Bu sensörün katalog üst debisinde yaklaşık 501 Hz beklenir.

TXT UTF-8 metin dosyasıdır; veriler virgülle ayrılır, ondalık nokta kullanılır. Excel/LibreOffice ile CSV olarak da içe aktarılabilir:

```text
# flowmeter / DGTT-015S
# label=su testi
# client_time=2026-11-26T21:00:00.000Z
# time_source=browser (unverified); elapsed time is monotonic
# pulses_per_liter=361.000000
# gpio=4; edge=falling; filter_us=100
sample,elapsed_ms,pulses,hz,flow_l_min,volume_l
1,1000,361,361.000,60.00000,1.000000
```

Başlangıç tarihi tarayıcı saatinden gelir; ESP'nin RTC/NTP saati yoktur. Ölçüm süreleri cihazın monotonik sayacından gelir.

## api

`akutestmap` gibi periyodik `GET /api/data` kullanılır. Bu arayüz saniyede bir sorgular. WebSocket veya harici sunucu gerekmez.

| Yöntem | Yol | İşlev / form alanları |
| --- | --- | --- |
| GET | `/api/server-info` | IP, port ve URL |
| GET | `/api/data` | Debi, hacim, Hz, pulse, kayıt ve hafıza durumu |
| POST | `/api/record/start` | `label`, `client_time`; mevcut dosya varsa 409 |
| POST | `/api/record/stop` | Kaydı kapat; tekrar çağırmak güvenli |
| GET | `/api/record/download` | `flowmeter.txt`; aktif kayıt varsa 409 |
| POST | `/api/record/delete` | `confirm=DELETE`; aktif kayıt varsa 409 |
| POST | `/api/storage/init` | `confirm=FORMAT`; yalnızca hafıza bağlanamamışsa biçimlendir |
| POST | `/api/settings` | `pulses_per_liter`; 1–100000, kayıt sırasında 409 |

POST gövdeleri `application/x-www-form-urlencoded`. Aynı AP'ye bağlanan cihazlar kayıt kontrolü yapabilir. Wi-Fi adını/parolasını `include/config.h` içinden değiştirip derleyebilirsin.

## kontroller ve commitler

```sh
./scripts/check.sh
pio run
./git-local.sh log --oneline
```

Bu çalışma ortamında `.git` salt okunur ve geçerli bir repo içermiyordu. Commitler proje içindeki `.local-git` deposunda tutuluyor; `./git-local.sh` standart Git komutlarını bu depoya yönlendirir. Mesajlar kısa, küçük harfli İngilizcedir. `.local-git` klasörünü silme; commit geçmişi orada. Normal yazılabilir bir ortama taşırken `.git` yoksa `.local-git` klasörünü `.git` olarak adlandırabilirsin.

Derleme araçları `.pio-core` altında tutulur. Michroma fontu referans projeden alındı; lisansı `web/fonts/OFL-Michroma.txt` içindedir.

Teknik dayanak: [Digital Flow üretici kataloğu, DGTT-015S bölümü](https://www.messe.de/apollo/hannover_messe_2020/obs/Binary/A1003835/1003835_02138998.pdf), [model ve kablo teknik föyü](https://image.makewebeasy.net/makeweb/0/Z7AdFybgt/Document/DGTT_015S_Specification_2025.pdf?v=202405291424), [Espressif C3 veri sayfası](https://www.espressif.com/sites/default/files/documentation/esp32-c3_datasheet_en.pdf).

Kontrol sonucu: ESP32-C3 firmware derlemesi ve `scripts/check.sh` başarılı. Playwright akış testi `tests/ui.cjs` içinde hazır; bu oturumun socket/Chrome süreç kısıtı nedeniyle tarayıcı testi çalıştırılamadı. Donanıma yükleme ve seri port üzerinden AP başlatma kontrolü başarılı. Kanal 6 ve 8,5 dBm ayarlı sürüm yüklendikten sonra kullanıcı telefonda ağı gördüğünü ve arayüzün açıldığını doğruladı. Gerçek sensör ölçümü ayrıca test edilmelidir. Yazılabilir normal bir ortamda Playwright kuruluysa `node tests/ui.cjs` ile çalıştırılır; `PLAYWRIGHT_MODULE` ve `CHROME_BIN` değişkenleriyle mevcut kurulum seçilebilir. Tarayıcı testi dosyaları ve API yanıtlarını kendi içinde karşılar; gerçek ESP API'sinin testi değildir.

Wi-Fi tanılaması: seri port 115200 baud ile her 3 saniyede `[health]` satırı verir. `ap=1 mode=2 ip=192.168.4.1` erişim noktası başlatma çağrısının başarılı olduğunu gösterir; `clients` bağlı istemci sayısıdır. Bu bilgi tek başına radyo üzerinden görünürlüğü doğrulamaz. RST veya USB yeniden takılmasında Linux port numarası değişebilir; `pio device list` ile yeni portu bul.

Seri portu açık bırakmayan tanılama komutu:

```sh
pio run --target serial-check
# Birden fazla kart varsa:
pio run --target serial-check --upload-port /dev/ttyACM0
```

Bu hedef 10 saniye dinler ve portu otomatik kapatır. Uzun süre açık kalan `monitor` oturumları sonraki yüklemeyi kilitleyebilir.

AP görünürlük tanılaması için kanal 6, açık SSID, 802.11 b/g/n ve en çok 8,5 dBm yayın gücü seçildi (`include/config.h`). Bunlar bir arıza nedenini kanıtlamaz; önce sensör bağlantıları ayrılmış, yalnız USB ile beslenen kartta telefonla görünürlük kontrol edilmelidir. API'nin AP başlatmayı başarılı bildirmesi, telefonun radyo sinyalini aldığını tek başına kanıtlamaz. [Espressif AP yapılandırması](https://docs.espressif.com/projects/arduino-esp32/en/latest/api/wifi.html).

2026-11-27 doğrulaması: önceki ayarlarda AP yazılımda açık görünmesine rağmen telefon SSID’yi göremedi. Kanal/yayın gücü/protokol ayarları birlikte güncellendi ve sensör ayrılmış USB kurulumunda kullanıcı **ağın göründüğünü ve arayüzün açıldığını** doğruladı. Bu nedenle sorunun tek başına hangi ayardan kaynaklandığı ayrıştırılmış değildir. Çalışan sürüm: kanal 6, görünür SSID, b/g/n, 8,5 dBm.
