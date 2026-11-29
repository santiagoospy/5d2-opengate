# 5D2 (fw 2.1.2): camino de imagen hacia el H.264

Medido en cámara (mlv_lite, modo video 1080p): raw máx 1880x1248 (3:2),
16:9 = 1880x1056. El sensor ya se lee completo (3x3) en modo video.

## Tablas ENGIO en ROM1 (reg, valor, ..., 0xFFFFFFFF)

Nombradas por strings en FFA09Dxx:

| función                         | tabla     |
|---------------------------------|-----------|
| SetIntermediatePass_x1          | FFCAB548  |
| SetIntermediatePassMagnify      | FFCAB688  |
| SetIntermediatePassH264_1080    | FFCAB7C8  |
| SetIntermediatePassH264_VGA     | FFCAB920  |

H264_1080 (FFCAB7C8):
- C0F1124C = 04D7074F  entrada 1872x1240
- C0F11250 = 005E0000  recorte inicio fila 94
- C0F11254 = 047A074F  recorte fin fila 1146 (=> 1872x1053, 16:9)
- C0F11548 = 1         resizer vertical modo ampliar
- C0F1154C = 00270028  proporción 39:40 (1053 -> 1080)
- C0F11550 = 00050333  parámetro (5, 819)
- C0F11558 = 437       salida 1080 líneas
- C0F1155C = 041C074F  entrada resizer 1872x1053
(horizontal 1872 -> 1920 ocurre en otra etapa)

H264_VGA usa las 1240 líneas completas (recorta costados a 4:3) => el camino
del H.264 acepta alto completo.

## Resizer (bloques C0F115 0x/4x)
- ratio = (min, max) de in:out reducido por mcd; modo 1 = ampliar, 0 = reducir
- param = (k, round(2^(k+10)/D)), D = parte de salida, k = ceil(log2 D) - 1
  (verificado en las ~30 tablas de la ROM)

## Open gate (src/opengate.c, parte del core en la rama clean)
Recorte 0..1239, reducir 31:27 => param (4, 607). Salida 1920x1080 con el
3:2 completo comprimido verticalmente; estirar alto x1.178 (1920x1272).
