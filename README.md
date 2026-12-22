# Kukla

Bağımsız bir C++ masaüstü 2D iskelet animasyonu editörü. "Kukla" geçici bir addır.

## Derleme

CMake 3.24+, Ninja ve C++20 destekli bir derleyici gerekir. SDL3, Dear ImGui ve
nlohmann/json ilk yapılandırmada resmi GitHub depolarından, sabit sürümlerle indirilir.

    cmake -S . -B build -G Ninja
    cmake --build build
    ctest --test-dir build --output-on-failure
    open build/Kukla.app --args "$PWD/examples/mascot.kukla.json"

## Demo

    build/kukla-demo examples/poyraz/poyraz.kukla.json

Tuşlar: 1-9 dosyadaki animasyonları sırayla oynatır, C kalabalık sahneyi açar. Kral Poyraz'da
1 bekleme, 2 el sallama, 3 sevinç, 4 alkış, 5 üzüntü, 6 şaşırma, 7 düşünme, 8 uyku.
`--record klasör` hepsini PNG kareleri olarak kaydeder.

Kral Poyraz ve Pıtır, Kukla için çizilmiş özgün karakterlerdir. Çizimlerini ve animasyonlarını
`examples/poyraz/source` ve `examples/pitir/source` içindeki `art.mjs` (Chrome gerekir) ve `rig.mjs` üretir. `rig.mjs`
yeniden çalıştırılırsa dosyada editörle yapılan değişikliklerin üzerine yazar.

Kral Gürbüz (`examples/gurbuz`) henüz tek bir 3D tasarım karesidir, iskeleti yoktur. Modeli
`source/scene.glsl` içindedir, `source/render.mjs` Chrome ile PNG'ye çevirir.

## Resimden karaktere

1. Yeni dosyayı kaydet, sonra PSD'yi pencereye bırak ya da Slots panelinden Import Layers'ı seç. Tuvalin
   tamamıyla dışa aktarılmış PNG'ler de olur. Her parça çizildiği yere gelir. Katman maskeleri,
   efektler ve karışım modları okunmaz.
2. B ile kemikleri çiz, her parçayı Properties'ten kemiğine bağla.
3. Trace Mesh parçanın dış hattından mesh çıkarır. T aracı nokta ekler, taşır ve siler (Alt ile tıkla).
4. Bend With Bones ilk ağırlıkları verir. P aracı seçili kemiğin ağırlığını boyar: Add, Remove, Smooth.
   Alt, eklemeyi silmeye çevirir. Cmd ile tıklamak boyanacak kemiği seçer.
5. Saç, kulak, etek gibi yumuşak kemiklere Properties'ten Add Physics ver. Oynatırken kendiliğinden
   sallanırlar. Duraklatılmış pozda fizik uygulanmaz. Oyunda karakteri başka yere ışınlayınca
   `Player::resetPhysics()` çağrılır.
6. Zaman çizelgesinde kutu çizerek ya da Shift ile birden çok kare seç, birlikte sürükle. Cmd+C ve
   Cmd+V kopyalar, Cmd+Shift+V karşı tarafa aynalı yapıştırır. Tek kemiğin kareleri, önce başka bir
   kemik seçilirse ona yapışır. Mirror to Other Side bir kolu resmi ve mesh'iyle karşıya kopyalar.
7. Zaman çizelgesindeki Graph seçili kemiğin eğrilerini gösterir, kareler ve kollar orada sürüklenir.
   Ghosts önceki ve sonraki pozları soluk çizer. Add... olay ve çizim sırası karesi ekler.
8. Properties'teki Cut To, bir slotu başka bir slotun mesh'iyle keser: göz bebeği göz akının dışına taşmaz.

## Yapı

- `core/`: motordan bağımsız çekirdek. Pencere ve grafik API'si bilmez.
- `editor/`: SDL3 + Dear ImGui + OpenGL 3.3 masaüstü uygulaması.
- `cli/`: aynı çekirdeği kullanan komut satırı aracı.
- `demo/`: editörden bağımsız örnek oynatıcı; oyunun çekirdeği nasıl kullanacağını gösterir.
- `mcp/`: agent'lar için MCP sunucusu (okuma, komut, poz, lint, render).
- `tests/`: çekirdek testleri ve gizli pencerede gerçek editörü süren testler.

## Agent kullanımı

Her düzenleme bir JSON komutudur. Editör de aynı komutları kullanır, bu yüzden
doğrulama ve geri alma ortaktır. Komut listesi `core/document.h` içindedir.

    build/kukla-cli apply dosya.json komutlar.json
    build/kukla-cli pose dosya.json [animasyon saniye]
    build/kukla-cli lint dosya.json
    build/Kukla.app/Contents/MacOS/Kukla dosya.json --screenshot editor.png
    build/Kukla.app/Contents/MacOS/Kukla dosya.json --animation wave --frames 6 --size 1500 400 --render serit.png

Editörde açık olan dosya diskte değişirse kendiliğinden yenilenir, bu yüzden agent ve
insan aynı dosyada yan yana çalışabilir.

Oyun tarafında animasyon oynatma `core/player.h` içindedir: katmanlar, geçişler, kuyruk ve olaylar.

Aynı işlemler MCP ile de yapılır. Sunucu yalnızca verilen klasördeki dosyalara erişir:

    claude mcp add kukla -- "$PWD/build/kukla-mcp" "$PWD/examples"

## Chat paneli

Editördeki Chat paneli bilgisayarda kurulu Claude Code'u kendi oturumunla çalıştırır, bu yüzden
API anahtarı gerekmez ama kullanım kendi limitinden düşer. Agent yalnızca yukarıdaki MCP araçlarını
kullanabilir ve açık dosyanın klasörüyle sınırlıdır.

## Clean-room kuralı

Spine runtime'larının kaynak koduna bakılmaz ve oradan kod alınmaz. Dosya formatı
bize aittir. Yalnızca herkese açık kullanıcı belgelerindeki kavramlar referans alınır.
