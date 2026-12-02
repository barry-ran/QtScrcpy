#include <QLineEdit>
#include "keymapvisual.h"
#include "keymapeditor.h"
#include "keymapfiles.h"
#include "../../QtScrcpy/QtScrcpyCore/include/keymapphysicalkey.h"

#include <QApplication>
#include <QCheckBox>
#include <QDir>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QEvent>
#include <QImage>
#include <QJsonArray>
#include <QJsonDocument>
#include <QListWidget>
#include <QMimeData>
#include <QMouseEvent>
#include <QPointF>
#include <QPushButton>
#include <QRegion>
#include <QTemporaryDir>
#include <QVariant>

namespace
{
void check(bool condition, const char *message)
{
    if (!condition) {
        qFatal("%s", message);
    }
}

QJsonObject json(const QByteArray &bytes)
{
    return QJsonDocument::fromJson(bytes).object();
}

void drag(QWidget *target, const QPointF &from, const QPointF &to)
{
    QMouseEvent down(QEvent::MouseButtonPress, from, target->mapToGlobal(from.toPoint()), Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
    QApplication::sendEvent(target, &down);
    QMouseEvent move(QEvent::MouseMove, to, target->mapToGlobal(to.toPoint()), Qt::NoButton, Qt::LeftButton, Qt::NoModifier);
    QApplication::sendEvent(target, &move);
    QMouseEvent up(QEvent::MouseButtonRelease, to, target->mapToGlobal(to.toPoint()), Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
    QApplication::sendEvent(target, &up);
}

void dropControl(QWidget *overlay, const QByteArray &type, const QPoint &point)
{
    QMimeData mime;
    mime.setData("application/x-qtscrcpy-keymap-control", type);
    QDragEnterEvent enter(point, Qt::CopyAction, &mime, Qt::LeftButton, Qt::NoModifier);
    QApplication::sendEvent(overlay, &enter);
    check(enter.isAccepted(), "the live image accepts the palette control");

    QDropEvent drop(QPointF(point), Qt::CopyAction, &mime, Qt::LeftButton, Qt::NoModifier);
    QApplication::sendEvent(overlay, &drop);
    check(drop.isAccepted(), "the control drop is accepted");
    QApplication::processEvents();
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
}

QImage overlayImage(QWidget *overlay)
{
    QImage image(overlay->size(), QImage::Format_ARGB32_Premultiplied);
    image.fill(Qt::transparent);
    overlay->render(&image, QPoint(), QRegion(), QWidget::DrawChildren);
    return image;
}

QRect paintedBounds(const QImage &image)
{
    int left = image.width();
    int right = -1;
    int top = image.height();
    int bottom = -1;
    for (int y = 0; y < image.height(); ++y) {
        const auto *pixels = reinterpret_cast<const QRgb *>(image.constScanLine(y));
        for (int x = 0; x < image.width(); ++x) {
            if (qAlpha(pixels[x]) > 8) {
                left = qMin(left, x);
                right = qMax(right, x);
                top = qMin(top, y);
                bottom = qMax(bottom, y);
            }
        }
    }
    return right < left ? QRect() : QRect(QPoint(left, top), QPoint(right, bottom));
}

QJsonObject onlyControl(const KeyMapEditor &editor)
{
    const QJsonArray nodes = json(editor.script()).value("keyMapNodes").toArray();
    check(nodes.size() == 1, "one drop creates one mapped control");
    return nodes.first().toObject();
}

void verifyVisualControls(KeyMapEditor &editor)
{
    const auto *tap = editor.findChild<QPushButton *>("keyMapPalette_KMT_CLICK");
    const auto *swipe = editor.findChild<QPushButton *>("keyMapPalette_KMT_DRAG");
    check(tap && swipe && !tap->icon().isNull() && !swipe->icon().isNull(), "palette displays visual controls");
    const QSize iconSize(32, 32);
    const QImage tapIcon = tap->icon().pixmap(iconSize).toImage();
    const QImage swipeIcon = swipe->icon().pixmap(iconSize).toImage();
    check(!tapIcon.isNull() && !swipeIcon.isNull() && tapIcon != swipeIcon,
          "tap and swipe have distinct palette glyphs");

    check(editor.loadScript({}), "start without placed controls");
    QWidget *overlay = editor.overlay();
    const QPoint first(450, 280);
    const QByteArray blank = editor.script();
    QMimeData mime;
    mime.setData("application/x-qtscrcpy-keymap-control", "KMT_CLICK");
    QDragEnterEvent enter(QPoint(390, 260), Qt::CopyAction, &mime, Qt::LeftButton, Qt::NoModifier);
    QApplication::sendEvent(overlay, &enter);
    QDragMoveEvent move(first, Qt::CopyAction, &mime, Qt::LeftButton, Qt::NoModifier);
    QApplication::sendEvent(overlay, &move);
    check(enter.isAccepted() && move.isAccepted() && paintedBounds(overlayImage(overlay)).contains(first),
          "the drop outline follows the dragged control across the video");
    QDragLeaveEvent leave;
    QApplication::sendEvent(overlay, &leave);
    check(paintedBounds(overlayImage(overlay)).isEmpty() && editor.script() == blank,
          "leaving the video removes the preview without placing a control");

    dropControl(overlay, "KMT_CLICK", first);
    const QJsonObject tapNode = onlyControl(editor);
    check(tapNode.value("type").toString() == "KMT_CLICK", "drop creates the requested control type");
    const QJsonObject touch = tapNode.value("pos").toObject();
    check(touch.value("x").toDouble() == 0.375 && touch.value("y").toDouble() == 0.4,
          "drop center maps to the underlying touch position");

    const QByteArray added = editor.script();
    check(editor.loadScript(added), "reload single marker");
    const QRect normalBounds = paintedBounds(overlayImage(overlay));
    check(normalBounds.isValid() && normalBounds.contains(first),
          "marker paints at the drop point inside the live image");

    auto boundTap = tapNode;
    boundTap.insert("key", "Key_R");
    auto boundMap = json(added);
    boundMap.insert("keyMapNodes", QJsonArray{boundTap});
    const QByteArray boundScript = QJsonDocument(boundMap).toJson();
    check(editor.loadScript(boundScript), "load a bound key for label preview");
    editor.setOverlayLabelsOnly(true);
    const QRect labelBounds = paintedBounds(overlayImage(overlay));
    check(labelBounds.isValid() && labelBounds.height() < normalBounds.height(),
          "labels draw text without the gameplay marker background");
    check(overlay->testAttribute(Qt::WA_TransparentForMouseEvents) && !overlay->acceptDrops(),
          "the labels allow physical mouse input through to the mirror");
    check(onlyControl(editor) == boundTap && !editor.isModified(),
          "switching preview style leaves the keymap untouched");
    editor.setOverlayLabelsOnly(false);
    check(!overlay->testAttribute(Qt::WA_TransparentForMouseEvents) && overlay->acceptDrops(),
          "editing restores overlay interaction");
    check(editor.loadScript(added), "restore the original marker for sizing checks");


    auto *controls = editor.findChild<QListWidget *>();
    check(controls != nullptr, "the placed controls list is available");
    controls->setCurrentRow(1);
    QApplication::processEvents();
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    check(controls->currentItem() && !controls->currentItem()->icon().isNull(),
          "the placed control keeps its visual in the list");
    auto *size = editor.findChild<QWidget *>("keyMapMarkerSize");
    check(size && size->setProperty("value", QVariant(150)), "marker visual size can be changed");
    const QJsonObject resized = onlyControl(editor);
    check(resized.value("editorVisual").toObject().value("scale").toDouble() == 1.5,
          "visual size is saved as an editor-only scale");
    check(resized.value("pos").toObject() == touch, "visual scale does not change the phone touch");
    check(editor.isModified(), "resizing a visual marks the map as modified");

    const QByteArray saved = editor.script();
    check(editor.loadScript(saved), "reload resized marker");
    const QRect largerBounds = paintedBounds(overlayImage(overlay));
    check(largerBounds.contains(first) && largerBounds.width() > normalBounds.width()
              && largerBounds.height() > normalBounds.height(),
          "the saved scale enlarges the marker around the same touch");

    check(editor.loadScript({}), "start with a new map for the Android key");
    const QPoint second(900, 525);
    dropControl(overlay, "KMT_ANDROID_KEY", second);
    const QJsonObject android = onlyControl(editor);
    check(android.value("type").toString() == "KMT_ANDROID_KEY" && !android.contains("pos"),
          "Android key remains a non-touch action");
    check(android.value("editorVisual").toObject().value("position").toObject()
              == QJsonObject({ { "x", 0.75 }, { "y", 0.75 } }),
          "Android key overlay position is stored separately from touch data");
    drag(overlay, QPointF(second), QPointF(first));
    check(onlyControl(editor).value("editorVisual").toObject().value("position").toObject() == touch,
          "an Android key marker can be moved over the image");
}

void verifySprintHandle(KeyMapEditor &editor)
{
    const QByteArray script = R"({
        "switchKey":"Key_QuoteLeft",
        "keyMapNodes":[{"type":"KMT_STEER_WHEEL",
            "centerPos":{"x":0.3,"y":0.6},"upKey":"Key_W","rightKey":"Key_D","downKey":"Key_S","leftKey":"Key_A",
            "upOffset":0.21567,"rightOffset":0.1,"downOffset":0.1,"leftOffset":0.1,
            "sprint":{"enabled":true,"key":"Key_Shift","multiplier":1.8}
        }]
    })";
    check(editor.loadScript(script), "sprint profile loads with a handle");
    auto *overlay = editor.overlay();
    const QJsonObject center = onlyControl(editor).value("centerPos").toObject();
    drag(overlay, QPointF(360, 241), QPointF(550, 283));
    const double gap = onlyControl(editor).value("sprint").toObject().value("gap").toDouble() * 84.0;
    check(qAbs(gap - 33.6) < 0.1, "sprint handle moves vertically and stores the gap");
    check(onlyControl(editor).value("centerPos").toObject() == center, "dragging the handle does not move the joystick");
    drag(overlay, QPointF(360, 283), QPointF(350, 120));
    check(onlyControl(editor).value("sprint").toObject().value("gap").toDouble() > 2.0,
          "the handle can travel farther than a single joystick radius");
    QApplication::processEvents();
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    auto *field = editor.findChild<QWidget *>("keyMapSprintGap");
    check(field && field->property("value").toDouble() > 180.0, "the numeric gap follows direct dragging");
    check(field->setProperty("value", 0.0)
              && onlyControl(editor).value("sprint").toObject().value("gap").toDouble(-1.0) == 0.0,
          "a zero gap makes the ring and handle touch");
    check(field->setProperty("value", 126.0)
              && qAbs(onlyControl(editor).value("sprint").toObject().value("gap").toDouble() - 1.5) < 0.001,
          "the numeric gap uses preview pixels and saves a proportional value");
    const QByteArray enlarged = editor.script();
    check(editor.loadScript(enlarged) && editor.script() == enlarged && editor.validate(),
          "handle position and joystick scale survive saving and reopening");
}

void verifyOpacity(KeyMapEditor &editor)
{
    const QByteArray opacityMap = R"({
        "switchKey":"Key_QuoteLeft",
        "mouseMoveMap":{
            "speedRatioX":1.0,"speedRatioY":1.0,"startPos":{"x":0.5,"y":0.5},
            "editorVisual":{"scale":1.4},
            "smallEyes":{"type":"KMT_CLICK","key":"Key_Alt","switchMap":false,
                         "pos":{"x":0.7,"y":0.5},"opacity":0.35,"futureField":true}
        },
        "keyMapNodes":[]
    })";
    const auto selectMouseLook = [&editor] {
        editor.findChild<QListWidget *>()->setCurrentRow(1);
        QApplication::processEvents();
        QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    };
    check(editor.loadScript(opacityMap), "load an imported mouse map with free-look opacity");
    selectMouseLook();
    auto *markerOpacity = editor.findChild<QWidget *>("keyMapMarkerOpacity");
    auto *freeLookOpacity = editor.findChild<QWidget *>("keyMapFreeLookOpacity");
    check(markerOpacity && markerOpacity->property("value").toInt() == 100 && freeLookOpacity
              && freeLookOpacity->property("value").toInt() == 35, "properties show both default and imported opacity");
    check(json(editor.script()) == json(opacityMap) && !editor.isModified(), "opening opacity properties preserves imported JSON");
    const int before = qAlpha(overlayImage(editor.overlay()).pixel(610, 360));
    check(markerOpacity->setProperty("value", 45), "change mouse-look opacity");
    check(qAlpha(overlayImage(editor.overlay()).pixel(610, 360)) < before, "the preview fades when opacity changes");
    check(json(editor.script()).value("mouseMoveMap").toObject().value("smallEyes").toObject().value("opacity").toDouble() == 0.35,
          "adjusting mouse-look opacity does not change free-look opacity");
    check(freeLookOpacity->setProperty("value", 10), "change free-look opacity separately");
    const QByteArray saved = editor.script();
    const auto mouse = json(saved).value("mouseMoveMap").toObject();
    check(mouse.value("opacity").toDouble() == 0.45 && mouse.value("editorVisual").toObject().value("scale").toDouble() == 1.4,
          "opacity changes preserve size");
    const auto freeLook = mouse.value("smallEyes").toObject();
    check(freeLook.value("opacity").toDouble() == 0.10 && freeLook.value("futureField").toBool(), "other free-look fields are kept");
    check(editor.loadScript(saved), "reload saved opacity settings");
    selectMouseLook();
    markerOpacity = editor.findChild<QWidget *>("keyMapMarkerOpacity");
    freeLookOpacity = editor.findChild<QWidget *>("keyMapFreeLookOpacity");
    check(markerOpacity && markerOpacity->property("value").toInt() == 45 && freeLookOpacity
              && freeLookOpacity->property("value").toInt() == 10, "both opacity values persist");
}

void verifyProfileFiles(const QByteArray &script)
{
    const QTemporaryDir temp(QDir::current().filePath("verify-profile-XXXXXX"));
    check(temp.isValid(), "temporary mapping folder is available");
    qputenv("QTSCRCPY_KEYMAP_PATH", (temp.path() + "/user").toLocal8Bit());
    qputenv("QTSCRCPY_DEFAULT_KEYMAP_PATH", (temp.path() + "/bundled").toLocal8Bit());
    KeyMapFiles::initialize();
    check(KeyMapFiles::isValidName("My game.json"), "the profile name is valid");
    check(KeyMapFiles::write("My game.json", script, false), "named profile saves");
    check(!KeyMapFiles::write("my game.json", "replacement", false), "case-only collision does not overwrite");
    check(!KeyMapFiles::write("../escape.json", script, false), "profile names cannot escape the folder");
    QByteArray read;
    check(KeyMapFiles::read("My game.json", read) && read == script, "saved profile reads back exactly");
    check(KeyMapFiles::write("My game.json", "updated", true), "explicit replacement is allowed");
    check(KeyMapFiles::read("My game.json", read) && read == "updated", "replacement is visible");
    check(!KeyMapFiles::read("missing.json", read), "missing profile is reported");
    check(KeyMapFiles::read(QString(), read) && read.isEmpty(), "empty profile requests ordinary control");
}
}

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    QWidget video;
    video.resize(1200, 700);
    video.show();
    KeyMapEditor editor(nullptr, &video);
    editor.overlay()->setGeometry(video.rect());
    editor.overlay()->show();
    editor.show();
    QApplication::processEvents();

    const QByteArray legacy = R"({
        "switchKey": "Key_QuoteLeft",
        "futureRootProperty": {"data": [true, 1.25]},
        "keyMapNodes": [
            {"type":"KMT_CLICK", "key":"Key_F", "switchMap":false, "comment":"existing",
             "pos":{"x":0.5,"y":0.5,"futurePositionProperty":true}, "futureControlProperty":{"data":"retained"}},
            {"type":"FUTURE_NODE", "futurePayload":[{"key":"annotation"}]}
        ]
    })";
    QString error;
    verifyProfileFiles(legacy);
    check(editor.loadScript(legacy, &error), "legacy script parses");
    check(editor.validate(&error), "legacy script validates");
    check(!editor.isModified(), "loaded mapping starts clean");
    check(json(editor.script()) == json(legacy), "unmodified mapping preserves all values");
    check(!editor.loadScript("{", &error), "malformed JSON is rejected");
    check(!editor.loadScript("[]", &error), "non-object JSON is rejected");
    check(json(editor.script()) == json(legacy), "invalid loads retain the current mapping");
    const QByteArray legacyOptional = R"({"switchKey":"Key_QuoteLeft","keyMapNodes":{},"mouseMoveMap":null})";
    check(editor.loadScript(legacyOptional, &error), "ignored legacy optional fields can be opened");
    check(json(editor.script()) == json(legacyOptional), "ignored legacy fields retain their values");
    check(editor.loadScript(legacy, &error), "switch back to the editable fixture");

    int dirty = 0;
    int clean = 0;
    QObject::connect(&editor, &KeyMapEditor::modifiedChanged, &editor, [&](bool modified) {
        modified ? ++dirty : ++clean;
    });
    drag(editor.overlay(), QPointF(600, 350), QPointF(300, 175));
    const auto edited = json(editor.script());
    const auto original = json(legacy);
    const auto editedControls = edited.value("keyMapNodes").toArray();
    const auto originalControls = original.value("keyMapNodes").toArray();
    const auto moved = editedControls.first().toObject();
    const auto position = moved.value("pos").toObject();
    check(position.value("x").toDouble() == 0.25 && position.value("y").toDouble() == 0.25,
          "drag moves touch position by normalized video coordinates");
    check(position.value("futurePositionProperty").toBool(), "position metadata survives drag");
    check(moved.value("futureControlProperty") == originalControls.first().toObject().value("futureControlProperty"),
          "control metadata survives drag");
    check(editedControls.at(1) == originalControls.at(1), "future controls survive edits");
    check(edited.value("futureRootProperty") == original.value("futureRootProperty"), "root metadata survives edits");
    check(editor.isModified() && dirty == 1, "the first edit marks the mapping dirty");
    editor.markSaved();
    check(!editor.isModified() && clean == 1, "markSaved resets the dirty state");

    const QByteArray sprint = R"({
        "switchKey":"Key_QuoteLeft",
        "keyMapNodes":[{"type":"KMT_STEER_WHEEL",
            "centerPos":{"x":0.3,"y":0.6},"upKey":"Key_W","rightKey":"Key_D","downKey":"Key_S","leftKey":"Key_A",
            "upOffset":0.1,"rightOffset":0.1,"downOffset":0.1,"leftOffset":0.1,
            "sprint":{"enabled":true,"key":"Key_Shift","multiplier":1.8,"futureSprintProperty":42}
        }]
    })";
    check(editor.loadScript(sprint, &error), "sprint mapping parses");
    check(editor.validate(&error), "enabled sprint mapping validates");

    auto *controls = editor.findChild<QListWidget *>();
    check(controls != nullptr, "control list is available");
    controls->setCurrentRow(1);
    QApplication::processEvents();

    QCheckBox *sprintToggle = nullptr;
    for (auto *box : editor.findChildren<QCheckBox *>()) {
        if (box->text() == "Hold to sprint" && !box->isHidden()) {
            sprintToggle = box;
            break;
        }
    }
    check(sprintToggle && sprintToggle->isChecked(), "sprint form loads enabled state");
    sprintToggle->click();
    const auto disabled = json(editor.script()).value("keyMapNodes").toArray().first().toObject().value("sprint").toObject();
    check(disabled.value("enabled").isBool() && !disabled.value("enabled").toBool(), "unchecking disables sprint in saved JSON");
    check(disabled.value("key").toString() == "Key_Shift" && disabled.value("multiplier").toDouble() == 1.8
           && disabled.value("futureSprintProperty").toInt() == 42, "disabling sprint preserves its settings");
    check(editor.validate(&error), "disabled sprint mapping validates");

    QByteArray badSprint = sprint;
    badSprint.replace("Key_Shift", "Key_W");
    check(editor.loadScript(badSprint, &error), "conflicting sprint mapping can still be edited");
    check(!editor.validate(&error), "validation rejects conflicting sprint direction key");
    badSprint = sprint;
    badSprint.replace("1.8", "1.0");
    check(editor.loadScript(badSprint, &error), "bad multiplier can still be edited");
    check(!editor.validate(&error), "validation rejects multiplier <= 1");
    check(editor.loadScript({}, &error) && editor.validate(&error), "blank mapping starts with a valid default switch key");
    verifyVisualControls(editor);
    check(editor.loadScript({}), "start quick placement with an empty map");
    QWidget *canvas = editor.overlay();
    const QPointF center(500, 300);
    QMouseEvent place(QEvent::MouseButtonPress, center, Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
    QApplication::sendEvent(canvas, &place);
    const auto quickTap = onlyControl(editor);
    check(quickTap.value("type").toString() == "KMT_CLICK"
              && quickTap.value("key").toString().isEmpty(),
          "an empty canvas click creates an unbound tap at that position");
    QMouseEvent openBinding(QEvent::MouseButtonDblClick, center, Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
    QApplication::sendEvent(canvas, &openBinding);
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    auto *record = editor.findChild<QPushButton *>("keyMapPrimaryBindingRecord");
    auto *field = record ? record->parentWidget()->findChild<QLineEdit *>() : nullptr;
    check(field, "a quick tap exposes the primary binding recorder");
    QKeyEvent assign(QEvent::KeyPress, Qt::Key_R, Qt::NoModifier);
    QApplication::sendEvent(field, &assign);
    check(onlyControl(editor).value("key").toString() == "Key_R", "double-click captures the next key");
    const double radius = KeyMapVisual::diameter(KeyMapVisual::Kind::Tap, canvas->size(), 1.0) / 2;
    const QPointF deletePoint = center + QPointF(radius - 8, -radius + 8);
    QMouseEvent remove(QEvent::MouseButtonPress, deletePoint, Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
    QApplication::sendEvent(canvas, &remove);
    check(json(editor.script()).value("keyMapNodes").toArray().isEmpty(), "the corner button removes the placed tap");
#ifdef Q_OS_WIN
    const QKeyEvent arabic(QEvent::KeyPress, 0x635, Qt::NoModifier, 0x11, 0, 0);
    const QKeyEvent release(QEvent::KeyRelease, Qt::Key_W, Qt::NoModifier, 0x11, 0, 0);
    check(qsc::physicalKey(arabic) == Qt::Key_W && qsc::physicalKey(release) == Qt::Key_W,
          "the same Windows position resolves across layouts");
#endif
    verifySprintHandle(editor);
    verifyOpacity(editor);

    return 0;
}
