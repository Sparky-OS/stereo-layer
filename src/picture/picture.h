// SPDX-License-Identifier: GPL-2.0-or-later
// SPDX-FileCopyrightText: 2026 Daniel Campos Ramos <Capitain_Jack@yahoo.com>

#pragma once
#include <QImage>
#include <QImageIOHandler>
#include <QString>
#include <stereo_layer_export.h>

class QImageReader;

namespace Stereo
{
enum class OutputMode { Unknown, Mono, Stereo, Anaglyph };

// How the views are drawn from a picture and its depth (libstereo-dibr, stereo-dibr.h): every path a choice; the defaults are the
// library's stereo_dibr_options_default(), the best way measured (docs/depth-defaults.md). range,
// zero and shift are for depth whose mark gives none (pixels of a view 1920 wide; zero from 0, the farthest, to 1).
struct DepthOptions {
    enum class View { Left, Center } view = View::Left;
    enum class Warp { Forward, Backward, Layered } warp = Warp::Layered;
    enum class Fill { Background, DepthAided, Telea, None, Pyramid } fill = Fill::DepthAided;
    bool smooth = false;
    double sigmaH = 10.0, sigmaV = 30.0;
    int radius = 5;
    double range = 58.0, zero = 0.5, shift = 0.0;
};

class STEREO_LAYER_EXPORT Picture
{
public:
    // Every packing of RFC 9559 StereoMode and H.264/H.265 Table D-8 (H.264 V15, 08/2024; D-9 in H.264 V16, 06/2026).
    // SideBySideQuincunx: side by side, each view quincunx sampled. FrameSequential and BlockLaced alternate views in time or
    // in a stream's blocks: a still never has
    // them, a video frame holds one view of them.
    // The depth layouts (docs/depth-marks.md) hold a picture and its depth map, from which the views are drawn
    // (fromDepth()): next to each other, one above the other, four rows (picture, depth, graphics, graphics depth: HDMI
    // 1.4a "L + depth + graphics + graphics-depth"), four quarters (picture, depth, background, background depth), or the
    // depth map as an image of its own. For them EyeOrder::LeftFirst is the picture first, RightFirst the depth first.
    enum class Layout {
        None,
        SideBySide,
        TopAndBottom,
        MultiView,
        Rows,
        Columns,
        Checkerboard,
        SideBySideQuincunx,
        FrameSequential,
        BlockLaced,
        DepthSideBySide,
        DepthTopAndBottom,
        DepthGraphics,
        DepthBackground,
        DepthSeparate
    };
    enum class EyeOrder { LeftFirst, RightFirst };
    enum class AnaglyphColorPair { None, RedCyan, GreenMagenta, AmberBlue };
    enum class Source { None, FileMark, User, Format, Detection, Shape };
    enum class View { Stereo, LeftOnly, RightOnly, Mono };
    struct Options {
        Layout inputLayout = Layout::None;
        EyeOrder inputOrder = EyeOrder::LeftFirst;
        AnaglyphColorPair anaglyph = AnaglyphColorPair::None;
        View view = View::Stereo;
        bool swapEyes = false;
    };

    using DepthOptions = Stereo::DepthOptions;
    // The picture the views of a picture with its depth map are drawn from, when the file also keeps the picture
    // before the camera's effects (a reader's third image: Dynamic Depth's Original image, GDepth's GImage): the
    // picture as the file shows it (the default, what a 2D screen shows), or that original.
    enum class DepthPicture { Shown, Original };

    // HEIF stem can keep a separate monoscopic primary. Stereo3DViewIndices names the two reader
    // images used for stereo, while original keeps the primary for the ordinary 2D view.
    static Picture load(const QString &path, const Options &options, OutputMode output);
    // load() with the user's choices for pictures with their depth map (fromDepth()): read from the file's readers,
    // the depth map is their second image (QImageReader::jumpToImage(1)) when the file's Stereo3DLayout is
    // "depthSeparate", read by its Stereo3DDepth text.
    static Picture load(const QString &path, const Options &options, const DepthOptions &depthOptions, DepthPicture depthPicture, OutputMode output);
    // The same two, saying why there is no picture: where the file cannot be opened or decoded (Qt's allocation limit, a damaged file)
    // the result is empty, as from the two above, and problem says why in a sentence for the person, in their language. It
    // names no file, the program that shows it does. The sentence is one of three: the picture's size, where it is more than the
    // program's allocation limit at the least its reader counts; the reader's reason and that the file may be damaged, where the
    // count is stated and the picture fits at it, or the program has no limit; and, under a limit, that it may be either, where
    // the picture fits at the least and nobody states the most, or the size. Stated is a count that Qt gives (the reader says a
    // pixel format), the format fixes (WebP, GIF, JPS and MPO: 8 bits a sample; DDS: 128 bits a pixel at the most) or the file
    // gives (JPEG 2000's components); HEIF, AVIF, JPEG XL, XCF, Krita, OpenRaster, camera raw, ICO and CUR state none. The size is the
    // one its reader takes: a WebP's canvas, a GIF's logical screen and a JPEG 2000's samples come from the file's first bytes, and an
    // ICO or a CUR is told without one. A file whose header its reader cannot read, where that reader says size and depth of its
    // files (TIFF, JPEG), is damaged, and so is one no reader knows, also when asked as an XBM. The layer also
    // writes a warning in the org.sparky.stereo.picture category, with the path, the size and the limit. problem is
    // empty when there is a picture. No reduced picture is handed over in its place (row 1316). An unmarked picture is judged and handed over as it is shown, after the file's own orientation (row 1318).
    static Picture load(const QString &path, const Options &options, OutputMode output, QString *problem);
    static Picture load(const QString &path, const Options &options, const DepthOptions &depthOptions, DepthPicture depthPicture, OutputMode output,
        QString *problem);
    // For pictures shown small, such as thumbnails: the policy of load() on an output that is not stereo, each image
    // decoded to fit within bound where the reader can, and the views scaled so that the pair side by side fits bound.
    // A file that cannot be a pair (no mark, no stereo format, no stereo shape) is not decoded: the result is empty.
    static Picture loadPair(const QString &path, const QSize &bound, const Options &options);
    // The same, saying why where the file could not be opened or decoded (a file that is no picture included), as load()
    // does; problem is empty where the file was judged, a pair or not.
    static Picture loadPair(const QString &path, const QSize &bound, const Options &options, QString *problem);
    static Picture loadPair(
        const QString &path, const QSize &bound, const Options &options, const DepthOptions &depthOptions, DepthPicture depthPicture);
    // Continue a reader whose primary image was already decoded, including an in-memory edited document.
    static Picture fromReader(QImageReader &reader, const QImage &primary, const QString &metadata, const QByteArray &format,
        const QByteArray &header, const Options &options, OutputMode output);
    static Picture fromImages(const QImage &image, const QImage &second, const QString &metadata, const QByteArray &format, const QByteArray &header,
        const Options &options, OutputMode output);
    static Picture fromImages(const QImage &image, const QImage &second, const QString &metadata, const QByteArray &format, const QByteArray &header,
        const Options &options, const DepthOptions &depthOptions, OutputMode output);
    // The same two for a viewer that decodes the file path itself (a document already in memory): the person's stored
    // choice for that file is applied with the caller's options exactly as load() applies it, a stored packing over
    // the file's mark included. A viewer that shows files through these shows them as the file manager does.
    static Picture fromReader(const QString &path, QImageReader &reader, const QImage &primary, const QString &metadata, const QByteArray &format,
        const QByteArray &header, const Options &options, OutputMode output);
    static Picture fromImages(const QString &path, const QImage &image, const QImage &second, const QString &metadata, const QByteArray &format,
        const QByteArray &header, const Options &options, OutputMode output);
    static Picture fromPackedImage(const QImage &image, Layout layout, EyeOrder order);
    // The two views of a packing that alternates them (FrameSequential, BlockLaced, MultiView): two decoded pictures in
    // turn, the first the left eye unless order is RightFirst, each with its own samples. Null when the sizes differ. The
    // same rule as stereo_gtk_unpack_pair() of the GTK layer.
    static Picture fromViewsInTurn(const QImage &first, const QImage &second, EyeOrder order);
    // The two views of picture drawn from depth, a gray image of any size (8 or 16 bits), read by depthMark, the
    // Stereo3DDepth mark of docs/depth-marks.md ("nearness" when empty: larger samples nearer). layer and layerDepth,
    // when given, are a second layer of the picture's size: the background it hides (layerIsBackground) or graphics over
    // it. The views have the picture's size; null when the images cannot be read or the mark is malformed.
    static Picture fromDepth(const QImage &picture, const QImage &depth, const QString &depthMark, const DepthOptions &options = {},
        const QImage &layer = {}, const QImage &layerDepth = {}, bool layerIsBackground = true);
    // Existing approximate colour reconstruction, for CPU and GPU consumers.
    // Row-major nonnegative weights and positive per-row divisors act on encoded
    // RGB, before transfer decoding. Retained channels are exact; mixed channels
    // are estimates, not recovery of colours discarded by the anaglyph encoder.
    // Return false for None/unknown, leaving the arrays zeroed (divisors one).
    static bool anaglyphTransform(AnaglyphColorPair pair, bool left, int weights[9], int divisors[3]);
    static Picture fromAnaglyph(const QImage &image, AnaglyphColorPair pair);
    static AnaglyphColorPair detectAnaglyph(const QImage &image);
    // Whether the two halves of an unmarked picture look like views of one scene, by its pixels, on a reduced copy
    // (stereo_policy_picture_pair_by_content()). For a program that wants the comparison: the decision of load(),
    // loadPair() and fromImages() does not ask it: an unmarked picture within the shape of a pair (2:1 to 3.6:1) is a
    // pair, as the last safety net, unless its halves are certainly two pictures (row 1311); a pair with little or no
    // depth is not told from two pictures by this comparison.
    static bool pairByContent(const QImage &image);
    // Whether the file says nothing of itself (no mark, no format that is one: JPS, MPO, the .pns name; no second picture;
    // not a drawing) and its shape as shown, after its own orientation (row 1318), is a side by side pair's (2:1 to 3.6:1,
    // no panorama mark): the pictures whose pair or flat verdict their halves decide (row 1311), a verdict that can be
    // wrong either way. A file manager offers such a file's per-file input menu whether it shows it flat or as a pair
    // (row 1316). The person's stored choice is not read. Reads the file's header (all of a JPEG's marker
    // segments and a PNG's chunks before its picture data), its size first, and asks for no picture. Some of KImageFormats'
    // and Qt's readers decode to say their size (measured: HEIF's and XBM's): a HEIF outside that shape, or one that holds
    // nothing but its picture, is told by its boxes instead; one with something more takes its reader's decode.
    static bool unmarkedInPairShape(const QString &path);
    // The turn load() applies to the file at path before it hands it over (row 1318): the file's own orientation where the
    // picture is handed over as shown (an unmarked picture, and any JPEG XL), none for a marked file, which is handed over
    // as stored, and none where the file's reader turns the picture itself and reports none (AVIF's). For a program that
    // turns pictures itself (an album's own rotation, the EXIF orientation it read): it turns only by what is left, never
    // again by this. Reads the file's header.
    static QImageIOHandler::Transformations appliedOrientation(const QString &path);
    static QString colorDisclaimer();
    // The user's correction stored with a file whose mark has its eyes the wrong way round (stereo-policy.h,
    // stereo_policy_file_swap_eyes()). load() and loadPair() apply it over the file's mark, on top of
    // Options::swapEyes. setUserSwapEyes() returns false where the file system keeps no extended attributes.
    static bool userSwapEyes(const QString &path);
    static bool setUserSwapEyes(const QString &path, bool swap);
    static bool canStoreUserSwapEyes(const QString &path);

    // The person's per-file choice, kept in the programs' own per-file store and never in the file
    // (stereo-policy.h, stereo_policy_file_choice()): the input packing chosen by hand with its order or its colours,
    // the view (View::Mono is "Not 3D") and the swap of the eyes. load() and loadPair() apply it to every caller, so a
    // file manager, its thumbnailer and a viewer show a file alike: a field the caller sets itself wins over the
    // stored one (a caller's own packing also over a stored Not 3D), the swaps add up (two swaps are none), and a
    // stored packing is the person's correction of that
    // file, so it comes before the file's mark; with no entry the mark decides, then the shape. fileChoice() gives
    // the choice in effect, a swap kept in the file's legacy attribute by an earlier version included (it is read,
    // never written). setFileChoice() keeps choice as the whole choice of that file (a default Options forgets the
    // file) and drops its cached thumbnails so they are made again; when the file carries the legacy attribute it is
    // taken into the store and removed from the file, or, where the file cannot be changed, left and counted. It
    // returns false with the reason in error when the store cannot be written: the choice is then not kept.
    static Options fileChoice(const QString &path);
    static bool hasFileChoice(const QString &path);
    static bool setFileChoice(const QString &path, const Options &choice, QString *error = nullptr);
    // Carries the stored choice of a file that a program renamed or moved from from to to, and when to is a folder, of
    // every file that was below it (stereo-policy.h, stereo_policy_move_file_choice()); call it after the move. A file
    // still at from was copied and keeps nothing new. Returns the new paths whose choice was carried; their cached
    // thumbnails are dropped, since one made before the choice arrived shows the file without it. When the store
    // cannot be changed, failed (when given) is true and error says why: the choices are then still at the old paths.
    // A program that renames or moves files through KIO needs no call of its own: FileChoiceMoves does it.
    static QStringList moveFileChoice(const QString &from, const QString &to, QString *error = nullptr, bool *failed = nullptr);
    // For a program's one-time move of its own per-file state onto the shared store: takes in a swap the program kept
    // for path in a file of its own, so that the file shows with swap from now on for every program. The file is not
    // touched: a swap an earlier version kept in the file's attribute stays there and is counted. A file that already
    // has a stored choice keeps it (it is the newer word), and true is returned. False with the reason in error when
    // the store cannot be written; the program then keeps its own state and tries again later.
    static bool adoptSwapEyes(const QString &path, bool swap, QString *error = nullptr);
    // Removes the thumbnails the desktop's cache keeps of path (Thumbnail Managing Standard, "Thumbnail Directory":
    // $XDG_CACHE_HOME/thumbnails/<size>/<MD5 of the URI>.png), so the next request makes them again.
    static void dropThumbnails(const QString &path);

    // success: the file was written. error says why it was not, or, with success, that the file carries the correction but the
    // choice kept for it could not be removed from the store: the picture is then shown with both, and the person is told.
    struct SaveResult {
        bool success = false;
        QString error;
    };
    // Only call after the person accepts Save to file. Rewrites metadata without recompression (a JPS or MPO descriptor,
    // a PNG's sTER chunk), verifies a temporary file before atomic replacement. View::Mono writes a mono
    // descriptor (a PNG loses its sTER chunk); LeftOnly/RightOnly keep both views. The legacy swap xattr is consumed on
    // success. A PNG takes only what sTER describes (PNG Extensions 1.4.0, 3.6): two pictures side by side, cut where
    // its decoder cuts them; anything else is refused with the reason.
    // The result is loaded as any program loads it and its eyes compared with those load() shows before the save; where they
    // would not be the same (an unmarked picture stored turned: a mark is read for the picture as stored, and the save
    // changes no pixel), it is refused with that reason.
    // What is saved is the file as load(path, options) shows it: the caller's options together with the file's
    // stored choice (setFileChoice()), combined as load() combines them. On success the file carries all of it, so
    // the stored choice is cleared here, for every program, and the file's thumbnails are made again; the caller clears
    // only what it keeps itself. On failure the file, the stored choice and the caller's own stay, and error says why.
    static SaveResult saveCorrection(const QString &path, const Options &options);
    // saveCorrection(path, {}) for a program's "save the correction into the file" action, called only after the
    // person chose it, with a plain reason for a file that has no stored choice or a format the save cannot write.
    static SaveResult saveFileChoice(const QString &path);

    // The size of the views of a picture that carries no mark and whose packing the person chose, side by side or top and
    // bottom (row 747). Nothing in such a file says whether each view was squeezed to fit one picture's frame (half size
    // views: a 3D television's or a game's capture, 1920x1080 holding two 960x1080 views, each shown as large as the
    // frame) or is a whole picture of its own (full size views: two square photos side by side, each shown as it is). So
    // the views are shown by the guess the layer makes for a mark without a size (stereo_policy_video_views_by_shape():
    // half when the frame has a single picture's shape, from 5:4 to 12:5), and the person corrects a wrong guess for the
    // file with setFileViewSize(), kept beside the file's choice in the shared store. A marked file, a picture that is a
    // pair by its shape alone and a video are shown as before. No view is resampled for it: the eyes are handed over as
    // they are, and oneViewSize() is the shape one view is shown at, which the compositor gives it once.
    enum class ViewSize { Unknown, Half, Full };
    // Half or Full, the size the file's views are shown at now (the person's word, else the guess); Unknown when the
    // question does not arise for the file (it has a mark, its chosen packing is not side by side or top and bottom, it
    // is shown flat, or it cannot be read as a picture).
    static ViewSize fileViewSize(const QString &path);
    // Keeps Half or Full for the file, beside its choice; Unknown forgets it, so the guess decides again. False with the
    // reason in error when the store cannot be written: the size is then not kept.
    static bool setFileViewSize(const QString &path, ViewSize size, QString *error = nullptr);
    // The size one view is shown at, in the picture's pixels: for a pair with half size views twice its samples' width
    // (side by side) or height (top and bottom), else the view's own size. It is the left view's, or the one picture's
    // when this is not a pair (Options::View::LeftOnly and RightOnly keep it). A program that lays out or zooms a pair
    // itself takes this size, never the view's samples' (Picture::left.size()).
    QSize oneViewSize() const;

    bool isStereo() const;
    // Both views side by side, left first, each at its own size, marked "sideBySideLeftFirst" in the image's
    // Stereo3DLayout text; a null image when this is not a pair.
    QImage sideBySide() const;
    QImage sideBySide(QImage::Format format) const;
    Picture swapped() const;
    QImage original;
    QImage left;
    QImage right;
    Layout layout = Layout::None;
    EyeOrder eyeOrder = EyeOrder::LeftFirst;
    AnaglyphColorPair anaglyph = AnaglyphColorPair::None;
    Source source = Source::None;
    bool approximateColor = false;
};
}
