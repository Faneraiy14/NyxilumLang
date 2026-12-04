fl-cosmetics-models
===================

Моделі й текстури косметики FL (09.10.2026, локальний git, НЕ запушено). Мета: щоб Нікіта (друг, малює в Blockbench) міг
допрацьовувати моделі, а майбутній мод у грі читав їх без ручної конвертації.

Склад (13 предметів каталогу хабу): 3 німби (halo-*), 3 крила (wings-*), 4 плащі (cape-*, стандарт 64x32), 3 накладки на скін
(overlay-*, PNG 64x64). Для німбів/крил/плащів у assets/<id>/: <id>.bbmodel (проєкт Blockbench з вбудованою текстурою - ДЖЕРЕЛО),
<id>.geo.json (Bedrock geometry для мода), <id>.png; assets/catalog.json (id, вид, рідкість, файли, точка кріплення).

Код: build.js (генератор стартових моделей кодом, детермінований), lib/png.js (PNG без залежностей), lib/paint.js (полотно, шум,
box-UV, атлас), lib/formats.js (IR <-> .bbmodel <-> Bedrock .geo.json), tools/bb2geo.js (після правок Нікіти:
node tools/bb2geo.js assets/<id>/<id>.bbmodel -> оновлює .geo.json і .png), preview/ (three.js-перегляд, node preview/serve.js 5180).

ВАЖЛИВО (перевірено на справжньому Blockbench 5.2.2, web.blockbench.net, через Codecs.project.load / Codecs.bedrock.compile):
- .bbmodel (format_version 4.9, model_format bedrock, box_uv) відкривається як проєкт: групи/кубики/повороти/текстура збережені, без помилок.
- Bedrock-експорт Blockbench ДЗЕРКАЛИТЬ X: pivot.x -> -pivot.x, origin.x -> -(from.x+size.x); повороти [-x,-y,z]; для розгортки по
  гранях up/down задаються з протилежного кута (uv=[x2,y2], uv_size=[x1-x2,y1-y2]). Це закладено в toGeo() і закріплено тестом
  test/oracle.test.js з еталонним виводом Blockbench. Круговий шлях bbmodel -> geo+png ідентичний build.js для всіх 10 моделей.
- build.js ПЕРЕЗАПИСУЄ assets/ - після того як художник правив модель, для неї build.js не запускати.
Обмеження: моделі блокові, згенеровані кодом (художня якість - заготовка); у самій грі не перевірено (мода ще нема); анімацій нема.
