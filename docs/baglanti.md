> Güncel pin seçimi: `include/config.h` içindeki `PULSE_PIN` **GPIO1**. Aşağıdaki GPIO4/D2 şeması önceki bağlantı örneğidir; sinyal ve 3K3 direncin sinyal ucu güncel seçili GPIO1’e bağlanır. BOOT düğmesi GPIO9’da ayrı okunur.

# dgtt-015s bağlantısı

Sensörü standart NPN açık kolektör çıkışlı DGTT-015S olarak bağlarız. [Model föyü](https://image.makewebeasy.net/makeweb/0/Z7AdFybgt/Document/DGTT_015S_Specification_2025.pdf?v=202405291424) beslemeyi 3–24 VDC, en çok 60 mA; renkleri kırmızı (+), siyah (−), beyaz (sinyal) olarak belirtir. Kablo renkleri farklıysa beslemeden önce kablo görevlerini doğrula.

Kullanıcının **3K3 = 3,3 kΩ** direnci seçildi. Tercih edilebilir alternatifler: 2,2 kΩ / 3,3 kΩ / 4,7 kΩ. 10 kΩ kısa kabloda denenebilir; uzun kablo ve yüksek hızda yükselme kenarının yeterli olduğu ölçülmelidir. 22 Ω ve 27 Ω uygun değildir. 22 kΩ ve 27 kΩ tek başına önerilmez. Standart ¼ W direnç yeterlidir; 3K3 üzerinde en fazla yaklaşık 3,3 mW harcanır.

```text
       DGTT-015S                       ESP32-C3 Super Mini

       kırmızı (+) ------------------- 5V (USB VBUS)
       siyah   (-) ------------------- GND
       beyaz   (out) -------+--------- GPIO4 (kart üzerindeki 4)
                            |
                          [3K3]  3,3 kΩ / yönü yok
                            |
                            +--------- 3V3

       ESP32-C3 besleme: USB
```

Direnç sinyal ile GND arasına değil, **sinyal ile 3V3 arasına** bağlanır. Sensör transistörü iletimdeyken beyaz hat düşük seviyeye iner. Transistör bırakınca direnç hattı 3,3 V'a yükseltir. Firmware düşen kenarı sayar. 3K3 ile sensör çıkışı yaklaşık 1 mA çeker. GPIO iç pull-up'ı yazılımda da açılır, fakat kablolu kurulum için harici direnç kullanılır.

ESP32 GPIO'ları 3,3 V mantıkla çalışır. 5 V sensör beslemesi GPIO'ya bağlanmaz; 5/12/24 V'a çekilen bir çıkış doğrudan ESP'ye verilmez. [Espressif veri sayfası](https://www.espressif.com/sites/default/files/documentation/esp32-c3_datasheet_en.pdf).

## ilk kurulum

1. USB ve harici güç bağlı değilken kabloları bağla.
2. Beyaz hattı eski bir sayaç/PLC'den ayır; başka cihaza bağlı pull-up varsa bu şema tek başına yeterli değildir.
3. Sensörün kırmızısını kartın **5V/VBUS**, siyahını **GND** pinine bağla. 5V pinini ve USB'den 5 V bulunduğunu kartına göre doğrula.
4. Beyazı **GPIO4**'e, 3K3 direnci de **GPIO4–3V3** arasına bağla.
5. USB ile besle; Wi-Fi ağına bağlan ve arayüzü aç.
6. Akış yokken pulse artmamalı; akışta artmalı. Akış yokken artıyorsa kablo, ortak GND ve parazit kontrol edilmeli. Sıfır sayım tek başına bağlantı testi değildir.
7. Bilinen bir hacim geçirerek K değerini kontrol et: `yeni K = sayılan pulse / gerçek litre`.

Sensör harici 5/12/24 V ile beslenecekse kırmızı harici +, siyah harici − ve ESP GND aynı noktaya bağlanır; ESP'yi USB besler. **Harici 12/24 V'u ESP'nin 5V veya 3V3 pinine verme.** NPN sinyal pull-up'ı yine yalnızca 3V3'e gider. Uzun/endüstriyel kabloda gürültü için uygun izolasyon veya sinyal şartlandırma gerekebilir; bu basit şema kısa kablolu masaüstü ilk kurulum içindir.

Soldaki parçanın `3/4"×3/8"`, ASTM/AISI/ASME yazıları mekanik bağlantı ve malzeme bilgileri; elektrik pin sırasını belirtmez. Akış yönünde sensör gövdesindeki oku izle. Basınç ve sıcaklık sınırları için kendi sensör etiketini/sertifikasını esas al; farklı katalog sürümlerindeki basınç değerleri aynı değil.

## paylaşılan kart şemasındaki pinler

USB soketi yukarı bakarken sağ sırada üstten: **5V, GND, 3V3, GPIO4 (D2)**. D2 bu kartın şemasında GPIO4 aliasıdır; GPIO2 değildir. Yanındaki RST yazısı reset düğmesinin etiketidir. Sensör beyazı ve 3K3 direncin bir ucu sağdaki 4. pinde birleşir; direncin diğer ucu 3. pin olan 3V3’e gider.
