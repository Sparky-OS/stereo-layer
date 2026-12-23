# Pictures whose reader counts more than their size and depth say

For `unmarkedchoicetest`, tests `countStatedByNobody` and `eightBitsByTheFormat` (row 1316).
Every picture is a drawn gradient made for these tests, small enough to be refused at an allocation limit of 1 MB.

| File | What it is | How it was made |
|---|---|---|
| `heic-chroma-444.heic` | 400x320, 8 bits, HEVC 4:4:4; its library counts 72 bits a pixel | libheif 1.23.6 with its x265 encoder, parameter `chroma` set to `444` |
| `xcf-layer-larger-than-canvas.xcf` | canvas 320x200, one RGBA layer of 800x600 | written from the XCF format's header, layer, hierarchy and level records, run-length coded tiles |
| `avif-clean-aperture.avif` | a picture of 1200x1000 shown through a clean aperture (`clap`) of 320x200 | libavif 1.4.2, `avifImage.clap` set with `AVIF_TRANSFORM_CLAP` |
| `jxl-frame-larger-than-canvas.jxl` | canvas 320x200, one frame of 1200x1000 cropped by it | libjxl 0.13.0, `JxlLayerInfo.have_crop` with negative offsets |
| `picture.gif` | 480x400, 256 greys | Pillow 13.0.0 |
