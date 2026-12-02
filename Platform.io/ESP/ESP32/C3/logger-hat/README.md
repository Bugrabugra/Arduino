# XIAO LOG (Logger HAT) – XIAO ESP32C3

Seeed Studio [XIAO LOG](https://www.seeedstudio.com/XIAO-LOG-p-6341.html) modülünün tüm özelliklerini gösteren PlatformIO uygulaması: SHT40 sıcaklık/nem, BH1750 ışık, PCF8563 RTC (zaman, timer kesmesi, deep sleep'ten uyandırma), D10 sensör beslemesi ve pil voltajı ölçümü. Web paneli + seri konsol.

## Kurulum

1. `include/secrets.example.h` dosyasını `include/secrets.h` olarak kopyala ve Wi-Fi bilgilerini yaz (sadece 2.4 GHz):
   ```c
   #define WIFI_SSID "ag-adi"
   #define WIFI_PASS "sifre"
   ```
2. Yükle ve seri monitörü aç:
   ```sh
   pio run -t upload
   pio device monitor
   ```
3. Paneli aç: **http://xiao-log.local** (veya seri monitörde yazan IP).
   Ağa bağlanamazsa kart kendi ağını açar: `XIAO-LOG` / `xiaolog123` → http://192.168.4.1

Seri konsolda `h` yazarak komut listesini görebilirsin.

## Pin bağlantıları (HAT V3 şeması)

| XIAO pini | GPIO | İşlev |
|---|---|---|
| D4 / SDA | 6 | I2C veri (10k pull-up HAT üzerinde) |
| D5 / SCL | 7 | I2C saat |
| D0 | 2 | PCF8563 INT (aktif düşük, open-drain) |
| D1 / A1 | 3 | Pil voltajı (100k/100k bölücü → ×2) |
| D10 | 10 | SHT40 + BH1750 + pil bölücüsü beslemesi |

| Cihaz | I2C adresi |
|---|---|
| BH1750 | `0x23` |
| SHT40 | `0x44` |
| PCF8563 | `0x51` |

## Pil ölçümü için gerekli bağlantı

> **Önemli:** HAT üzerindeki `BAT` girişi **sadece ölçüm içindir**. C3'ü beslemez ve pili şarj etmez. Pil, C3'ün kendi BAT pedlerinde kalmalıdır.

HAT'teki `BAT+` yalnızca D10 ile açılıp kapanan bir MOSFET ve 100k/100k voltaj bölücüye gider. HAT'in pin başlıklarında BAT hattı yoktur, bu yüzden pili C3'e bağlamak HAT'in voltajı görmesi için yeterli değildir. **Ek bir kablo gerekir:**

```
LiPo (+) ──┬── XIAO ESP32C3 BAT+ pedi   (besleme + şarj)
           └── Logger HAT BAT+          (sadece ölçüm)  ← bu kabloyu ekle
LiPo (–) ──── XIAO ESP32C3 BAT– pedi    (HAT GND'si pin başlıkları üzerinden ortak)
```

Adımlar:

1. LiPo pil, C3'ün altındaki **BAT+ / BAT–** pedlerine bağlı kalsın.
2. Pilin artı ucundan (veya C3'ün BAT+ pedinden) HAT üzerindeki **BAT+** noktasına bir kablo lehimle.
3. HAT'in BAT GND noktası isteğe bağlıdır. Toprak, pin başlıkları üzerinden zaten ortaktır.
4. **Kutuplara dikkat et.** HAT'te ters bağlantı koruması yoktur.

### Okuma nasıl çalışır

- D10 `HIGH` olduğunda bölücü devreye girer ve D1/A1'de pil voltajının yarısı oluşur. Yazılım 16 örnek alıp ortalamasını ×2 ile çarpar (`xlog::readBattery()`).
- D10 `LOW` iken (sensör beslemesi kapalı, deep sleep) bölücü akım çekmez ve okuma yapılamaz. Panelde değer `–` görünür.
- Bölücü açıkken çekilen akım yaklaşık 20 µA'dır.

### Beklenen değerler

| Durum | Panelde görülen |
|---|---|
| Kablo bağlı değil | ~0 V, "no battery?" |
| Pil bağlı, USB yok | Pilin gerçek voltajı (3.3–4.2 V) |
| Pil bağlı, USB takılı (şarj oluyor) | Şarj voltajı (~4.0–4.2 V). Yüzde olduğundan yüksek görünür |
| Pil bağlı, USB takılı, şarj bitti | ~4.1–4.2 V |

Gerçek doluluk oranını görmek için USB'yi çıkar ve voltajın oturması için birkaç dakika bekle. Paneldeki yüzde, tipik bir LiPo deşarj eğrisinden yapılan kaba bir tahmindir.

### USB ve pil birlikte

USB ve pil aynı anda bağlı olabilir. C3 USB'den beslenir ve kendi şarj devresiyle pili şarj eder. HAT'e çekilen ölçüm kablosu bu işleme karışmaz.

## Notlar

- **D10 kapalıyken I2C:** sensörlerin beslemesi kesildiğinde I2C hattı aşağı çekilebilir. Bu durumda RTC de taramada görünmeyebilir. Bu donanımın davranışıdır.
- **D0 açılış pini:** D0, ESP32-C3'ün açılış (strapping) pini GPIO2'dir. RTC INT aktif (LOW) iken reset atılırsa kart açılmayabilir. Yazılım açılışta INT'i hemen bırakır.
- **Sıcaklık okuması:** Wi-Fi ve CPU ısısı SHT40 okumasını bir miktar yükseltebilir.
- **Deep sleep ve seri bağlantı:** deep sleep sırasında USB seri bağlantısı kopar. Kart RTC tarafından uyandırılınca yeniden bağlanır.

## Dosyalar

| Dosya | İçerik |
|---|---|
| `src/xiao_log.h/.cpp` | SHT40, BH1750, PCF8563, pil ve güç sürücüleri (harici kütüphane yok) |
| `src/web_ui.h` | Web paneli (HTML/JS) |
| `src/main.cpp` | Wi-Fi, web sunucusu, NTP → RTC, seri konsol, deep sleep |
| `include/secrets.h` | Wi-Fi bilgileri (git'e eklenmez) |

## Kaynaklar

- Ürün sayfası: https://www.seeedstudio.com/XIAO-LOG-p-6341.html
- Donanım ve şema: https://github.com/potblitd/XIAO-log
