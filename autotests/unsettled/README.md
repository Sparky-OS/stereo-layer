# Pictures whose reader counts more than their size and depth say

For `unmarkedchoicetest`, tests `countStatedByNobody`, `eightBitsByTheFormat` (row 1316) and `sizeSaidIsNotTheOneTaken` (row 1366).
Every picture was drawn for these tests, small enough to be refused at an allocation limit of 1 MB (the GIF of 2400x2100: 19 MB).

| File | What it is | How it was made |
|---|---|---|
| `heic-chroma-444.heic` | 400x320, 8 bits, HEVC 4:4:4; its library counts 72 bits a pixel | libheif 1.23.6 with its x265 encoder, parameter `chroma` set to `444` |
| `xcf-layer-larger-than-canvas.xcf` | canvas 320x200, one RGBA layer of 800x600 | written from the XCF format's header, layer, hierarchy and level records, run-length coded tiles |
| `avif-clean-aperture.avif` | a picture of 1200x1000 shown through a clean aperture (`clap`) of 320x200 | libavif 1.4.2, `avifImage.clap` set with `AVIF_TRANSFORM_CLAP` |
| `jxl-frame-larger-than-canvas.jxl` | canvas 320x200, one frame of 1200x1000 cropped by it | libjxl 0.13.0, `JxlLayerInfo.have_crop` with negative offsets |
| `picture.gif` | 480x400, 256 greys | Pillow 13.0.0 |
| `webp-animated-pillow.webp` | 640x512, two frames; its reader says no size of one it refuses | Pillow 13.0.0, `save_all`, `lossless` |
| `webp-animated-imagemagick.webp` | the same shape by a second writer | ImageMagick 7.1.2-38, two images of one colour, `webp:lossless=true` |
| `gif-first-frame-smaller-than-screen.gif` | a screen of 2400x2100, a first frame of 60x50; its reader says 60x50 | ImageMagick 7.1.2-38, `-repage 2400x2100+0+0` on the first image |
