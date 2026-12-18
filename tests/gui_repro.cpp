#define private public
#define protected public
#include "mainwindow.h"
#include "breadcrumbbar.h"
#include "hivedialog.h"
#include "hivemessagebox.h"
#include "icondelegate.h"
#include "sidebar.h"
#include "toolbar.h"
#include <QPushButton>
#include <QToolButton>
#include <QLabel>
#undef private
#undef protected

#include <QtTest/QtTest>
#include <QRegularExpression>
#include <QAbstractButton>
#include <QAction>
#include <QClipboard>
#include <QCompleter>
#include <QDialogButtonBox>
#include <QInputDialog>
#include <QLineEdit>
#include <QMenu>
#include <QMenuBar>
#include <QGuiApplication>
#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusInterface>
#include <QDBusMessage>
#include <QDBusObjectPath>
#include <QKeySequence>
#include <QMimeData>
#include <QTemporaryDir>
#include <QTimer>
#include <QDir>
#include <QFile>
#include <QProcess>
#include <QElapsedTimer>
#include <QAbstractItemView>
#include <QAbstractScrollArea>
#include <QDropEvent>
#include <QImage>
#include <QIcon>
#include <QItemSelectionModel>
#include "directorymodel.h"
#include "iconview.h"
#include "listview.h"
#include "columnsview.h"
#include "galleryview.h"
#include "droplistview.h"
#include "dragdrop.h"
#include "bos_window_controls.h"

class GuiRepro : public QObject {
    Q_OBJECT
private slots:
    void iconCopyPaste();
    void listCopyPaste();
    void contextMenuCopyNoSelection();
    void pasteIntoSelectedFolder();
    void concurrentCopyProgress();
    void pasteByteProgressReachesSidebar();
    void columnsDragDropBothDirections();
    void dropInEveryView();
    void dropFileIntoFolderItem();
    void dragFileIntoFolderStartsDrag();
    void recentListLoadsWithoutBlocking();
    void dropThroughFilterIntoFolderItem();
    void dropReplaceShowsWarning();
    void pasteReplaceShowsWarning();
    void globalMenuBarIsAvailable();
    void globalMenuIsExportedOverDBus();
    void longIconNameIsElided();
    void trashSidebarRowAndToolbarButton();
    void f2RenamesSelectedItem();
    void shiftDeleteRemovesSelectedItem();
    void zoomButtonReflectsMaximizedState();
    void locationBarCtrlLAndEscape();
    void locationBarNavigatesFoldersFilesAndHistory();
    void locationBarInvalidStaysEditing();
    void locationBarTabAndCompleterClick();
};

class DragSpyIconView : public IconView
{
public:
    bool dragStarted = false;

protected:
    void startDrag(Qt::DropActions actions) override
    {
        dragStarted = true;
        IconView::startDrag(actions);
    }
};

static void writeFile(const QString &p, const QByteArray &d="data") { QFile f(p); QVERIFY(f.open(QIODevice::WriteOnly)); f.write(d); f.close(); }
static void waitForModel(DirectoryModel *m) { for(int i=0;i<400;i++){ QCoreApplication::processEvents(); if(m->rowCount()>0) return; QTest::qWait(20);} }

static void armReplaceDialogButton(const QByteArray &objectName, bool *clicked)
{
    QTimer::singleShot(0, [objectName, clicked]() {
        for (QWidget *widget : QApplication::topLevelWidgets()) {
            auto *dialog = qobject_cast<HiveDialog *>(widget);
            if (!dialog)
                continue;
            if (auto *button = dialog->findChild<QAbstractButton *>(QString::fromLatin1(objectName))) {
                button->click();
                if (clicked)
                    *clicked = true;
            }
            return;
        }
    });
}

static bool fileHasContent(const QString &path, const QByteArray &expected)
{
    QFile file(path);
    return file.open(QIODevice::ReadOnly) && file.readAll() == expected;
}

void GuiRepro::iconCopyPaste() {
    QTemporaryDir td; QDir(td.path()).mkpath("dst");
    writeFile(td.path()+"/a.txt","hello");
    MainWindow w(QUrl::fromLocalFile(td.path()));
    w.show(); QVERIFY(QTest::qWaitForWindowExposed(&w));
    auto *model = w.findChild<DirectoryModel*>(); QVERIFY(model); waitForModel(model);
    QCOMPARE(model->rowCount(), 2); // a.txt and dst? dst is dir; a.txt file - both in same dir
    auto *icon = w.findChild<IconView*>(); QVERIFY(icon);
    icon->setFocus(); QTest::qWait(50);
    // find a.txt
    QModelIndex fileIdx;
    for(int i=0;i<model->rowCount();++i){ auto idx=model->index(i,0); if(idx.data(DirectoryModel::NameRole).toString()=="a.txt") fileIdx=idx; }
    QVERIFY(fileIdx.isValid());
    icon->selectionModel()->clearSelection();
    icon->selectionModel()->select(fileIdx, QItemSelectionModel::ClearAndSelect);
    icon->setCurrentIndex(fileIdx);
    QTest::qWait(50);
    w.copySelection();
    QTest::qWait(50);
    const QMimeData *cm = QApplication::clipboard()->mimeData();
    QVERIFY2(cm && cm->hasUrls(), "icon copy failed");
    w.navigateTo(QUrl::fromLocalFile(td.path()+"/dst"), true);
    QTest::qWait(300);
    w.pasteClipboard();
    QTest::qWait(300);
    QVERIFY(QFileInfo::exists(td.path()+"/dst/a.txt"));
}

void GuiRepro::listCopyPaste() {
    QTemporaryDir td; QDir(td.path()).mkpath("dst");
    writeFile(td.path()+"/b.txt","world");
    MainWindow w(QUrl::fromLocalFile(td.path()));
    w.show(); QVERIFY(QTest::qWaitForWindowExposed(&w));
    auto *model = w.findChild<DirectoryModel*>(); QVERIFY(model); waitForModel(model);
    w.setViewMode(1); QTest::qWait(100);
    auto *list = w.findChild<ListView*>(); QVERIFY(list);
    list->setFocus(); QTest::qWait(50);
    QModelIndex fileIdx;
    for(int i=0;i<model->rowCount();++i){ auto idx=model->index(i,0); if(idx.data(DirectoryModel::NameRole).toString()=="b.txt") fileIdx=idx; }
    QVERIFY(fileIdx.isValid());
    list->selectionModel()->clearSelection();
    list->selectionModel()->select(fileIdx, QItemSelectionModel::ClearAndSelect|QItemSelectionModel::Rows);
    list->setCurrentIndex(fileIdx);
    QTest::qWait(50);
    w.copySelection();
    QTest::qWait(50);
    const QMimeData *cm = QApplication::clipboard()->mimeData();
    QVERIFY2(cm && cm->hasUrls(), "list copy failed");
    w.navigateTo(QUrl::fromLocalFile(td.path()+"/dst"), true);
    QTest::qWait(300);
    w.pasteClipboard();
    QTest::qWait(300);
    QVERIFY(QFileInfo::exists(td.path()+"/dst/b.txt"));
}

void GuiRepro::contextMenuCopyNoSelection() {
    QTemporaryDir td; QDir(td.path()).mkpath("dst");
    writeFile(td.path()+"/c.txt","ctx");
    MainWindow w(QUrl::fromLocalFile(td.path()));
    w.show(); QVERIFY(QTest::qWaitForWindowExposed(&w));
    auto *model = w.findChild<DirectoryModel*>(); QVERIFY(model); waitForModel(model);
    auto *icon = w.findChild<IconView*>(); QVERIFY(icon);
    icon->selectionModel()->clearSelection(); icon->setCurrentIndex(QModelIndex());
    QTest::qWait(50);
    QApplication::clipboard()->clear();
    // Current bug: right-click Copy on an unselected item calls copySelection() which reads selectedUrls() -> empty.
    // Verify selection is empty
    QVERIFY(w.selectedUrls().isEmpty());
    // Simulate: user right-clicks c.txt and chooses Copy. Current code does copySelection().
    w.copySelection();
    QTest::qWait(50);
    const QMimeData *cm = QApplication::clipboard()->mimeData();
    // Documenting current behavior: this is empty - bug to fix.
    QVERIFY(!(cm && cm->hasUrls()));
}

void GuiRepro::pasteIntoSelectedFolder() {
    QTemporaryDir td; QDir(td.path()).mkpath("dst");
    writeFile(td.path()+"/d.txt","data");
    MainWindow w(QUrl::fromLocalFile(td.path()));
    w.show(); QVERIFY(QTest::qWaitForWindowExposed(&w));
    auto *model = w.findChild<DirectoryModel*>(); QVERIFY(model); waitForModel(model);
    QModelIndex fileIdx, dirIdx;
    for(int i=0;i<model->rowCount();++i){ auto idx=model->index(i,0); if(idx.data(DirectoryModel::NameRole).toString()=="d.txt") fileIdx=idx; if(idx.data(DirectoryModel::NameRole).toString()=="dst") dirIdx=idx; }
    QVERIFY(fileIdx.isValid()); QVERIFY(dirIdx.isValid());
    auto *icon = w.findChild<IconView*>();
    icon->selectionModel()->select(fileIdx, QItemSelectionModel::ClearAndSelect);
    icon->setCurrentIndex(fileIdx);
    w.copySelection(); QTest::qWait(50);
    // Paste target when right-clicking folder should be that folder. Current pasteClipboard uses m_current - bug.
    // Document current: paste goes to m_current.
    w.pasteClipboard(); QTest::qWait(300);
    // Current behavior: pasted into current dir, so unique copy in root
    QVERIFY(QFileInfo::exists(td.path()+"/d (copy).txt") || QFileInfo::exists(td.path()+"/d (1).txt"));
}


void GuiRepro::concurrentCopyProgress() {
    Sidebar sb;
    const int id1 = sb.beginCopyProgress(QStringLiteral("Copying ubuntu.iso"), 1);
    const int id2 = sb.beginCopyProgress(QStringLiteral("Copying debian.iso"), 1);
    QVERIFY(id1 > 0 && id2 > id1);
    QVERIFY(!sb.m_copySection->isHidden());
    QCOMPARE(sb.m_copyTasks.size(), 2);
    QSignalSpy spy(&sb, &Sidebar::copyCancelRequested);
    sb.m_copyTasks[1].cancel->click();
    QCOMPARE(spy.count(), 1);
    QCOMPARE(spy.at(0).at(0).toInt(), id2);
    sb.updateCopyProgress(id1, 1, 1, QStringLiteral("ubuntu.iso 1/1"));
    sb.endCopyProgress(id1);
    QCOMPARE(sb.m_copyTasks.size(), 1);
    QVERIFY(!sb.m_copySection->isHidden());
    sb.endCopyProgress(id2);
    QCOMPARE(sb.m_copyTasks.size(), 0);
    QVERIFY(sb.m_copySection->isHidden());
}

void GuiRepro::pasteByteProgressReachesSidebar() {
    QTemporaryDir td; QVERIFY(td.isValid());
    QDir(td.path()).mkpath("dst");
    QByteArray data(24 * 1024 * 1024, 'z');
    writeFile(td.path()+"/big.iso", data);
    MainWindow w(QUrl::fromLocalFile(td.path()));
    w.show(); QVERIFY(QTest::qWaitForWindowExposed(&w));
    w.copyUrls({QUrl::fromLocalFile(td.path()+"/big.iso")});
    w.navigateTo(QUrl::fromLocalFile(td.path()+"/dst"), true);
    QTest::qWait(100);
    w.pasteClipboard();

    bool sawBytes = false;
    int bestPercent = -1;
    for (int i = 0; i < 400; ++i) {
        QCoreApplication::processEvents();
        if (!w.m_sidebar->m_copyTasks.isEmpty()) {
            const QString txt = w.m_sidebar->m_copyTasks.first().label->text();
            const QRegularExpression re(QStringLiteral("(\\d+)%"));
            const auto match = re.match(txt);
            if (match.hasMatch()) bestPercent = qMax(bestPercent, match.captured(1).toInt());
            if (bestPercent > 0) { sawBytes = true; break; }
        }
        QTest::qWait(10);
    }
    QVERIFY2(sawBytes, "sidebar percentage did not advance");
    for (int i = 0; i < 800 && !w.m_sidebar->m_copyTasks.isEmpty(); ++i) {
        QCoreApplication::processEvents(); QTest::qWait(10);
    }
    QVERIFY(QFileInfo::exists(td.path()+"/dst/big.iso"));
}


static bool sendDrop(QWidget *target, const QList<QUrl> &urls, Qt::DropAction action)
{
    QMimeData mime;
    mime.setUrls(urls);
    QDropEvent event(QPointF(4, qMax(20, target->height() - 6)), action, &mime, Qt::LeftButton, Qt::NoModifier);
    bool accepted = false;
    if (auto *pane = dynamic_cast<DropListView *>(target)) accepted = pane->applyDrop(&event);
    else if (auto *icon = dynamic_cast<IconView *>(target)) accepted = icon->applyDrop(&event);
    else if (auto *list = dynamic_cast<ListView *>(target)) accepted = list->applyDrop(&event);
    else QCoreApplication::sendEvent(target, &event);
    return accepted;
}

static bool waitForFile(const QString &path)
{
    for (int i = 0; i < 600; ++i) {
        QCoreApplication::processEvents();
        if (QFileInfo::exists(path)) return true;
        QTest::qWait(10);
    }
    return false;
}

void GuiRepro::columnsDragDropBothDirections() {
    QTemporaryDir td; QVERIFY(td.isValid());
    QDir(td.path()).mkpath("dst");
    writeFile(td.path()+"/left.txt", "from-left");
    writeFile(td.path()+"/dst/right.txt", "from-right");

    MainWindow w(QUrl::fromLocalFile(td.path()));
    w.show(); QVERIFY(QTest::qWaitForWindowExposed(&w));
    w.setViewMode(2);
    QTest::qWait(100);
    auto *cv = w.findChild<ColumnsView*>(); QVERIFY(cv);

    const QUrl leftUrl = QUrl::fromLocalFile(td.path());
    const QUrl rightUrl = QUrl::fromLocalFile(td.path()+"/dst");
    cv->switchActivePane();
    cv->setDirectory(rightUrl);
    cv->switchActivePane();
    cv->setDirectory(leftUrl);
    QTest::qWait(100);

    auto panes = cv->findChildren<QListView *>();
    QCOMPARE(panes.size(), 2);
    DropListView *left = nullptr;
    DropListView *right = nullptr;
    for (auto *pane : panes) {
        auto *dropPane = static_cast<DropListView *>(pane);
        if (dropPane->dirModel->directory() == leftUrl) left = dropPane;
        if (dropPane->dirModel->directory() == rightUrl) right = dropPane;
    }
    QVERIFY(left && right);

    // Left -> right
    QVERIFY2(sendDrop(right, {QUrl::fromLocalFile(td.path()+"/left.txt")}, Qt::CopyAction),
             "drop on right pane was rejected");
    QVERIFY2(waitForFile(td.path()+"/dst/left.txt"), "left->right copy did not finish");

    // Right -> left
    QVERIFY2(sendDrop(left, {QUrl::fromLocalFile(td.path()+"/dst/right.txt")}, Qt::CopyAction),
             "drop on left pane was rejected");
    QVERIFY2(waitForFile(td.path()+"/right.txt"), "right->left copy did not finish");
}

void GuiRepro::dropInEveryView() {
    QTemporaryDir td; QVERIFY(td.isValid());
    QDir(td.path()).mkpath("dst");
    writeFile(td.path()+"/icon.txt", "icon");
    writeFile(td.path()+"/list.txt", "list");
    writeFile(td.path()+"/gallery.txt", "gallery");

    MainWindow w(QUrl::fromLocalFile(td.path()));
    w.show(); QVERIFY(QTest::qWaitForWindowExposed(&w));

    auto *icon = w.findChild<IconView*>(); QVERIFY(icon);
    w.setViewMode(0); w.navigateTo(QUrl::fromLocalFile(td.path()+"/dst"), false); QTest::qWait(50);
    QVERIFY2(sendDrop(icon, {QUrl::fromLocalFile(td.path()+"/icon.txt")}, Qt::CopyAction), "icon drop rejected");
    QVERIFY2(waitForFile(td.path()+"/dst/icon.txt"), "icon drop did not finish");

    auto *list = w.findChild<ListView*>(); QVERIFY(list);
    w.setViewMode(1); w.navigateTo(QUrl::fromLocalFile(td.path()+"/dst"), false); QTest::qWait(50);
    QVERIFY2(sendDrop(list, {QUrl::fromLocalFile(td.path()+"/list.txt")}, Qt::CopyAction), "list drop rejected");
    QVERIFY2(waitForFile(td.path()+"/dst/list.txt"), "list drop did not finish");

    // The view's own model directory is the drop target for the gallery strip.
    auto *gallery = w.findChild<GalleryView*>(); QVERIFY(gallery);
    w.setViewMode(3); w.navigateTo(QUrl::fromLocalFile(td.path()+"/dst"), false); QTest::qWait(50);
    auto *strip = gallery->findChild<QAbstractItemView*>(); QVERIFY(strip);
    QVERIFY2(sendDrop(strip, {QUrl::fromLocalFile(td.path()+"/gallery.txt")}, Qt::CopyAction), "gallery drop rejected");
    QVERIFY2(waitForFile(td.path()+"/dst/gallery.txt"), "gallery drop did not finish");
}

void GuiRepro::dropFileIntoFolderItem()
{
    QTemporaryDir td; QVERIFY(td.isValid());
    QDir(td.path()).mkpath("dst");
    writeFile(td.path()+"/into-folder.txt", "data");

    MainWindow w(QUrl::fromLocalFile(td.path()));
    w.show(); QVERIFY(QTest::qWaitForWindowExposed(&w));
    w.setViewMode(0);
    auto *icon = w.findChild<IconView*>(); QVERIFY(icon);
    auto *model = qobject_cast<DirectoryModel*>(icon->model()); QVERIFY(model);
    waitForModel(model);

    QModelIndex folder;
    for (int i = 0; i < model->rowCount(); ++i) {
        const QModelIndex idx = model->index(i, 0);
        if (idx.data(DirectoryModel::NameRole).toString() == QStringLiteral("dst")) {
            folder = idx;
            break;
        }
    }
    QVERIFY(folder.isValid());
    const QPoint center = icon->visualRect(folder).center();

    QMimeData dropMime;
    dropMime.setUrls({QUrl::fromLocalFile(td.path()+"/into-folder.txt")});
    QDropEvent dropEvent(QPointF(center), Qt::CopyAction, &dropMime, Qt::LeftButton, Qt::NoModifier);
    QVERIFY2(icon->applyDrop(&dropEvent),
             "drop onto folder icon was rejected");
    QVERIFY2(waitForFile(td.path()+"/dst/into-folder.txt"),
             "file was not copied into the dropped folder");
}

void GuiRepro::dragFileIntoFolderStartsDrag()
{
    QTemporaryDir td; QVERIFY(td.isValid());
    QDir(td.path()).mkpath("dst");
    writeFile(td.path()+"/mouse-drag.txt", "data");

    MainWindow w(QUrl::fromLocalFile(td.path()));
    w.show(); QVERIFY(QTest::qWaitForWindowExposed(&w));
    w.setViewMode(0);
    auto *icon = w.findChild<IconView*>(); QVERIFY(icon);
    auto *model = qobject_cast<DirectoryModel*>(icon->model()); QVERIFY(model);
    waitForModel(model);

    // The view only starts a drag when the model advertises draggable items.
    QVERIFY(model->supportedDragActions().testFlag(Qt::CopyAction));
    QVERIFY(model->supportedDragActions().testFlag(Qt::MoveAction));
    QVERIFY(icon->dragEnabled());

    QModelIndex file, folder;
    for (int i = 0; i < model->rowCount(); ++i) {
        const QModelIndex idx = model->index(i, 0);
        const QString name = idx.data(DirectoryModel::NameRole).toString();
        if (name == QStringLiteral("mouse-drag.txt")) file = idx;
        if (name == QStringLiteral("dst")) folder = idx;
    }
    QVERIFY(file.isValid()); QVERIFY(folder.isValid());
    QVERIFY(file.flags().testFlag(Qt::ItemIsDragEnabled));

    // Qt only calls startDrag() when the model marks items as draggable and
    // advertises supported drag actions. Without either, the mouse gesture
    // becomes rubber-band selection and no file can be dragged anywhere.
    DragSpyIconView spy;
    spy.setDirectoryModel(model);
    spy.resize(600, 400);
    spy.show();
    QVERIFY(QTest::qWaitForWindowExposed(&spy));
    const QPoint spyFrom = spy.visualRect(file).center();
    QTest::mousePress(spy.viewport(), Qt::LeftButton, Qt::NoModifier, spyFrom);
    QTest::mouseMove(spy.viewport(), spyFrom + QPoint(60, 0), 30);
    QVERIFY2(spy.dragStarted, "dragging a file did not call startDrag()");
    QTest::mouseRelease(spy.viewport(), Qt::LeftButton, Qt::NoModifier,
                        spyFrom + QPoint(60, 0));
}

void GuiRepro::recentListLoadsWithoutBlocking()
{
    QTemporaryDir td; QVERIFY(td.isValid());
    const QString file = td.path() + QStringLiteral("/recent-sample.txt");
    writeFile(file, "x");
    const QString db = td.path() + QStringLiteral("/database");

    QProcess python;
    python.start(QStringLiteral("python3"), QStringList{
        QStringLiteral("-c"),
        QStringLiteral(
            "import sqlite3,sys\n"
            "c=sqlite3.connect(sys.argv[1])\n"
            "c.execute('CREATE TABLE ResourceInfo (targettedResource TEXT, title TEXT, mimetype TEXT)')\n"
            "c.execute('CREATE TABLE ResourceEvent (targettedResource TEXT, start INTEGER, end INTEGER)')\n"
            "c.execute('INSERT INTO ResourceInfo VALUES (?,?,?)',(sys.argv[2],'recent-sample.txt','text/plain'))\n"
            "c.execute('INSERT INTO ResourceEvent VALUES (?,?,?)',(sys.argv[2],10,20))\n"
            "c.commit()\n"),
        db, file});
    if (!python.waitForFinished(5000) || python.exitCode() != 0)
        QSKIP("python3 with sqlite3 is not available");

    qputenv("HIVE_RECENT_DATABASE", db.toUtf8());
    DirectoryModel model;
    QElapsedTimer timer;
    timer.start();
    model.setDirectory(QUrl(QStringLiteral("recentlyused:/")));
    QVERIFY2(timer.elapsed() < 1000, "recent listing must not block the caller");
    QTRY_VERIFY_WITH_TIMEOUT(model.rowCount() > 0, 5000);
    QCOMPARE(model.index(0, 0).data(DirectoryModel::NameRole).toString(),
             QStringLiteral("recent-sample.txt"));
    qunsetenv("HIVE_RECENT_DATABASE");
}

void GuiRepro::dropThroughFilterIntoFolderItem()
{
    QTemporaryDir td; QVERIFY(td.isValid());
    QDir(td.path()).mkpath("dst");
    writeFile(td.path()+"/filter-drop.txt", "data");

    MainWindow w(QUrl::fromLocalFile(td.path()));
    w.show(); QVERIFY(QTest::qWaitForWindowExposed(&w));
    w.setViewMode(0);
    auto *icon = w.findChild<IconView*>(); QVERIFY(icon);
    auto *model = qobject_cast<DirectoryModel*>(icon->model()); QVERIFY(model);
    waitForModel(model);

    QModelIndex folder;
    for (int i = 0; i < model->rowCount(); ++i) {
        const QModelIndex idx = model->index(i, 0);
        if (idx.data(DirectoryModel::NameRole).toString() == QStringLiteral("dst")) {
            folder = idx;
            break;
        }
    }
    QVERIFY(folder.isValid());
    const QPoint center = icon->visualRect(folder).center();

    QMimeData dropMime;
    dropMime.setUrls({QUrl::fromLocalFile(td.path()+"/filter-drop.txt")});
    QDropEvent dropEvent(QPointF(center), Qt::CopyAction, &dropMime, Qt::LeftButton, Qt::NoModifier);
    DragDrop::DropTargetFilter *filter = nullptr;
    for (QObject *child : icon->children()) {
        if (auto *candidate = dynamic_cast<DragDrop::DropTargetFilter*>(child)) {
            filter = candidate;
            break;
        }
    }
    QVERIFY(filter);
    QVERIFY(filter->eventFilter(icon->viewport(), &dropEvent));
    QVERIFY(dropEvent.isAccepted());
    QVERIFY2(waitForFile(td.path()+"/dst/filter-drop.txt"),
             "filter drop onto folder did not copy the file");
}


void GuiRepro::dropReplaceShowsWarning()
{
    QTemporaryDir td; QVERIFY(td.isValid());
    QDir(td.path()).mkpath(QStringLiteral("dst"));
    const QString source = td.path() + QStringLiteral("/replace-drop.txt");
    const QString destination = td.path() + QStringLiteral("/dst/replace-drop.txt");
    writeFile(source, "new");
    writeFile(destination, "old");

    MainWindow w(QUrl::fromLocalFile(td.path()));
    w.show();
    QVERIFY(QTest::qWaitForWindowExposed(&w));
    w.setViewMode(0);
    auto *icon = w.findChild<IconView *>(); QVERIFY(icon);
    auto *model = qobject_cast<DirectoryModel *>(icon->model()); QVERIFY(model);
    waitForModel(model);

    QModelIndex folder;
    for (int i = 0; i < model->rowCount(); ++i) {
        const QModelIndex idx = model->index(i, 0);
        if (idx.data(DirectoryModel::NameRole).toString() == QStringLiteral("dst")) {
            folder = idx;
            break;
        }
    }
    QVERIFY(folder.isValid());
    const QPoint center = icon->visualRect(folder).center();
    QMimeData dropMime;
    dropMime.setUrls({QUrl::fromLocalFile(source)});

    bool clicked = false;
    armReplaceDialogButton("cancelButton", &clicked);
    QDropEvent cancelEvent(QPointF(center), Qt::CopyAction, &dropMime, Qt::LeftButton, Qt::NoModifier);
    icon->applyDrop(&cancelEvent);
    QVERIFY2(clicked, "a replace warning should be shown before overwriting a file");
    QTest::qWait(200);
    QVERIFY2(fileHasContent(destination, "old"), "Cancel must keep the destination untouched");
    QVERIFY(!QFileInfo::exists(td.path() + QStringLiteral("/dst/replace-drop (copy).txt")));

    clicked = false;
    armReplaceDialogButton("replaceButton", &clicked);
    QDropEvent replaceEvent(QPointF(center), Qt::CopyAction, &dropMime, Qt::LeftButton, Qt::NoModifier);
    icon->applyDrop(&replaceEvent);
    QVERIFY2(clicked, "the replace warning should be shown for the second drop too");
    bool replaced = false;
    for (int i = 0; i < 100 && !replaced; ++i) {
        QTest::qWait(20);
        replaced = fileHasContent(destination, "new");
    }
    QVERIFY2(replaced, "Replace did not overwrite the destination file");
}

void GuiRepro::pasteReplaceShowsWarning()
{
    QTemporaryDir td; QVERIFY(td.isValid());
    const QString dst = td.path() + QStringLiteral("/dst");
    QVERIFY(QDir(td.path()).mkpath(dst));

    // Context-menu Paste calls pasteInto() directly (Ctrl+V calls the same
    // function through pasteClipboard()). Copy first, then replace.
    const QString copySource = td.path() + QStringLiteral("/paste-replace.txt");
    const QString copyTarget = dst + QStringLiteral("/paste-replace.txt");
    writeFile(copySource, "new");
    writeFile(copyTarget, "old");
    MainWindow w(QUrl::fromLocalFile(td.path()));
    w.show(); QVERIFY(QTest::qWaitForWindowExposed(&w));
    w.copyUrls({QUrl::fromLocalFile(copySource)});

    bool clicked = false;
    armReplaceDialogButton("cancelButton", &clicked);
    w.pasteInto(QUrl::fromLocalFile(dst));
    QVERIFY2(clicked, "copy/paste must warn before replacing an existing file");
    QVERIFY2(fileHasContent(copyTarget, "old"), "Cancel must keep the pasted-over file intact");

    clicked = false;
    armReplaceDialogButton("replaceButton", &clicked);
    w.pasteInto(QUrl::fromLocalFile(dst));
    QVERIFY2(clicked, "the replace warning must be shown for paste too");
    bool replaced = false;
    for (int i = 0; i < 100 && !replaced; ++i) {
        QTest::qWait(20);
        replaced = fileHasContent(copyTarget, "new");
    }
    QVERIFY2(replaced, "Replace did not overwrite the pasted file");

    // Cut + paste goes through the same funnel and must also ask first.
    const QString cutSource = td.path() + QStringLiteral("/cut-replace.txt");
    const QString cutTarget = dst + QStringLiteral("/cut-replace.txt");
    writeFile(cutSource, "moved");
    writeFile(cutTarget, "stale");
    w.cutUrls({QUrl::fromLocalFile(cutSource)});
    clicked = false;
    armReplaceDialogButton("replaceButton", &clicked);
    w.pasteInto(QUrl::fromLocalFile(dst));
    QVERIFY2(clicked, "cut/paste must warn before replacing an existing file");
    bool moved = false;
    for (int i = 0; i < 100 && !moved; ++i) {
        QTest::qWait(20);
        moved = !QFileInfo::exists(cutSource) && fileHasContent(cutTarget, "moved");
    }
    QVERIFY2(moved, "Replace did not complete the cut/paste operation");

    // Ctrl+V is handled by pasteClipboard(), which delegates to pasteInto().
    const QString shortcutSource = td.path() + QStringLiteral("/shortcut-replace.txt");
    const QString shortcutTarget = dst + QStringLiteral("/shortcut-replace.txt");
    writeFile(shortcutSource, "shortcut");
    writeFile(shortcutTarget, "old");
    w.copyUrls({QUrl::fromLocalFile(shortcutSource)});
    w.navigateTo(QUrl::fromLocalFile(dst), true);
    auto *model = w.findChild<DirectoryModel *>(); QVERIFY(model); waitForModel(model);
    clicked = false;
    armReplaceDialogButton("replaceButton", &clicked);
    w.pasteClipboard();
    QVERIFY2(clicked, "Ctrl+V paste must warn before replacing an existing file");
    bool shortcutPasted = false;
    for (int i = 0; i < 100 && !shortcutPasted; ++i) {
        QTest::qWait(20);
        shortcutPasted = fileHasContent(shortcutTarget, "shortcut");
    }
    QVERIFY2(shortcutPasted, "Ctrl+V Replace did not overwrite the destination");
}

void GuiRepro::globalMenuBarIsAvailable()
{
    QTemporaryDir td; QVERIFY(td.isValid());
    MainWindow w(QUrl::fromLocalFile(td.path()));
    w.show(); QVERIFY(QTest::qWaitForWindowExposed(&w));

    QMenu *bar = w.menuRoot(); QVERIFY(bar);
    QCOMPARE(bar->objectName(), QStringLiteral("hiveMenuBar"));

    QStringList titles;
    for (QAction *action : bar->actions()) titles << action->text();
    QStringList expected;
    expected << QStringLiteral("File") << QStringLiteral("Edit") << QStringLiteral("View")
             << QStringLiteral("Go") << QStringLiteral("Help");
    QCOMPARE(titles, expected);

    auto findMenu = [bar](const QString &title) -> QMenu * {
        for (QAction *action : bar->actions()) {
            if (action->text() == title)
                return action->menu();
        }
        return nullptr;
    };
    auto findAction = [](QMenu *menu, const QString &text) -> QAction * {
        if (!menu) return nullptr;
        for (QAction *action : menu->actions()) {
            if (action->text() == text)
                return action;
        }
        return nullptr;
    };

    QMenu *edit = findMenu(QStringLiteral("Edit")); QVERIFY(edit);
    QVERIFY(findAction(edit, QStringLiteral("Cut")));
    QVERIFY(findAction(edit, QStringLiteral("Copy")));
    QVERIFY(findAction(edit, QStringLiteral("Paste")));
    QAction *rename = findAction(edit, QStringLiteral("Rename")); QVERIFY(rename);
    QCOMPARE(rename, w.m_renameAction);
    QCOMPARE(findAction(edit, QStringLiteral("Delete")), w.m_deleteAction);

    QMenu *view = findMenu(QStringLiteral("View")); QVERIFY(view);
    QAction *icons = findAction(view, QStringLiteral("Icon View")); QVERIFY(icons);
    QVERIFY(icons->isChecked());
    QAction *list = findAction(view, QStringLiteral("List View")); QVERIFY(list);
    list->trigger();
    QTest::qWait(50);
    auto *listView = w.findChild<ListView *>(); QVERIFY(listView);
    QVERIFY(listView->isVisible());

    QVERIFY(findMenu(QStringLiteral("File")));
    QVERIFY(findMenu(QStringLiteral("Go")));
    QVERIFY(findMenu(QStringLiteral("Help")));
}

void GuiRepro::globalMenuIsExportedOverDBus()
{
    if (QGuiApplication::platformName() == QStringLiteral("offscreen"))
        QSKIP("DBusMenu registration requires a real windowing system");

    QTemporaryDir td; QVERIFY(td.isValid());
    MainWindow w(QUrl::fromLocalFile(td.path()));
    w.show(); QVERIFY(QTest::qWaitForWindowExposed(&w));

    const bool wayland = QGuiApplication::platformName() == QStringLiteral("wayland");
    const QString expectedService = QDBusConnection::sessionBus().baseService();
    const QString expectedPath = QStringLiteral("/org/bee/hive/MenuBar");

    if (wayland) {
        // Di Wayland window ID Qt bersifat sintetis, jadi registrar X11 tidak
        // bisa dipakai. Verifikasi langsung objek DBusMenu yang diekspor.
        QDBusInterface menu(expectedService, expectedPath,
                            QStringLiteral("com.canonical.dbusmenu"),
                            QDBusConnection::sessionBus());
        bool valid = menu.isValid();
        for (int i = 0; i < 40 && !valid; ++i) {
            QTest::qWait(50);
            valid = menu.isValid();
        }
        QVERIFY2(valid, "DBusMenu object was not exported on Wayland");

        const QDBusMessage layout = menu.call(QStringLiteral("GetLayout"), 0, 1, QStringList());
        QCOMPARE(layout.type(), QDBusMessage::ReplyMessage);
        const QVariantList args = layout.arguments();
        QVERIFY(args.size() >= 2);
        return;
    }

    auto *busIface = QDBusConnection::sessionBus().interface();
    if (!busIface || !busIface->isServiceRegistered(QStringLiteral("com.canonical.AppMenu.Registrar")))
        QSKIP("AppMenu registrar is not available");

    // Registrasi jendela sekarang asinkron setelah show; tunggu sebentar.
    QDBusMessage reply;
    QString service;
    QDBusObjectPath path;
    for (int i = 0; i < 40; ++i) {
        QDBusMessage call = QDBusMessage::createMethodCall(
            QStringLiteral("com.canonical.AppMenu.Registrar"),
            QStringLiteral("/com/canonical/AppMenu/Registrar"),
            QStringLiteral("com.canonical.AppMenu.Registrar"),
            QStringLiteral("GetMenuForWindow"));
        call << static_cast<quint32>(w.winId());
        reply = QDBusConnection::sessionBus().call(call, QDBus::Block, 500);
        if (reply.type() == QDBusMessage::ReplyMessage && reply.arguments().size() >= 2) {
            service = reply.arguments().at(0).toString();
            path = reply.arguments().at(1).value<QDBusObjectPath>();
            if (!service.isEmpty() && !path.path().isEmpty())
                break;
        }
        QTest::qWait(50);
    }
    QCOMPARE(reply.type(), QDBusMessage::ReplyMessage);
    QVERIFY(reply.arguments().size() >= 2);
    QVERIFY(!service.isEmpty());
    QVERIFY(!path.path().isEmpty());

    QDBusInterface menu(service, path.path(), QStringLiteral("com.canonical.dbusmenu"),
                        QDBusConnection::sessionBus());
    QVERIFY(menu.isValid());
    const QDBusMessage layout = menu.call(QStringLiteral("GetLayout"), 0, 1, QStringList());
    QCOMPARE(layout.type(), QDBusMessage::ReplyMessage);
    const QVariantList args = layout.arguments();
    QVERIFY(args.size() >= 2);
}

void GuiRepro::longIconNameIsElided() {
    QTemporaryDir td; QVERIFY(td.isValid());
    const QString name = QStringLiteral("this_is_a_very_long_image_filename_that_must_not_be_cut_in_half_by_the_icon_grid.png");
    QImage(32, 32, QImage::Format_ARGB32).save(td.path() + "/" + name, "PNG");

    MainWindow w(QUrl::fromLocalFile(td.path()));
    w.show(); QVERIFY(QTest::qWaitForWindowExposed(&w));
    auto *model = w.findChild<DirectoryModel *>(); QVERIFY(model); waitForModel(model);

    auto *icon = w.findChild<IconView *>(); QVERIFY(icon);
    QVERIFY2(!icon->wordWrap(), "icon labels must not wrap into the grid edge");
    QCOMPARE(icon->textElideMode(), Qt::ElideRight);

    QModelIndex idx;
    for (int i = 0; i < model->rowCount(); ++i) {
        const QModelIndex candidate = model->index(i, 0);
        if (candidate.data(DirectoryModel::NameRole).toString() == name) { idx = candidate; break; }
    }
    QVERIFY(idx.isValid());

    ElidedIconDelegate delegate;
    QStyleOptionViewItem option;
    option.rect = QRect(0, 0, 132, 132);
    delegate.initStyleOption(&option, idx);
    // Delegate sengaja membungkus label sampai 3 baris (seperti Dolphin) dan
    // mengelide baris terakhir; WrapText tetap diperlukan agar style Qt
    // menggambar tiap baris, sedangkan elide bawaan dimatikan.
    QVERIFY2(option.features & QStyleOptionViewItem::WrapText, "multi-line labels need WrapText");
    QCOMPARE(option.textElideMode, Qt::ElideNone);
    QVERIFY2(option.text != name, "long name must be wrapped/elided");
    const QStringList lines = option.text.split(QLatin1Char('\n'));
    QVERIFY2(lines.size() >= 2 && lines.size() <= 3, "label must wrap into at most 3 lines");
    const int labelWidth = qMax(20, option.rect.width() - 16);
    for (const QString &line : lines) {
        QVERIFY2(option.fontMetrics.horizontalAdvance(line) <= labelWidth,
                 "wrapped line still exceeds the cell width");
    }
    QVERIFY2(lines.last().endsWith(QChar(0x2026)), "last line must be elided with an ellipsis");
}


void GuiRepro::trashSidebarRowAndToolbarButton()
{
    QTemporaryDir td; QVERIFY(td.isValid());

    MainWindow w(QUrl::fromLocalFile(td.path()));
    w.show(); QVERIFY(QTest::qWaitForWindowExposed(&w));

    auto *sidebar = w.findChild<Sidebar *>(); QVERIFY(sidebar);
    bool hasTrash = false;
    for (const Sidebar::Row &row : sidebar->m_rows) {
        if (row.url == QUrl(QStringLiteral("trash:/")))
            hasTrash = true;
    }
    QVERIFY2(hasTrash, "sidebar must expose the Trash location");

    auto *toolbar = w.findChild<Toolbar *>(); QVERIFY(toolbar);
    QVERIFY2(!toolbar->m_emptyTrashButton->isVisibleTo(toolbar),
             "Empty Trash button must be hidden outside Trash");

    w.navigateTo(QUrl(QStringLiteral("trash:/")), true);
    QVERIFY2(toolbar->m_emptyTrashButton->isVisibleTo(toolbar),
             "Empty Trash button must appear in Trash");
}

static QAction *findActionByShortcut(QWidget *window, const QKeySequence &shortcut)
{
    const QList<QAction *> actions = window->findChildren<QAction *>();
    for (QAction *action : actions) {
        if (action->shortcut() == shortcut)
            return action;
    }
    return nullptr;
}

void GuiRepro::f2RenamesSelectedItem()
{
    QTemporaryDir td;
    QVERIFY(td.isValid());
    writeFile(td.path() + QStringLiteral("/f2.txt"), "data");

    MainWindow w(QUrl::fromLocalFile(td.path()));
    w.show();
    QVERIFY(QTest::qWaitForWindowExposed(&w));
    w.activateWindow();
    auto *model = w.findChild<DirectoryModel *>();
    QVERIFY(model);
    waitForModel(model);
    auto *icon = w.findChild<IconView *>();
    QVERIFY(icon);

    QModelIndex fileIdx;
    for (int i = 0; i < model->rowCount(); ++i) {
        const QModelIndex idx = model->index(i, 0);
        if (idx.data(DirectoryModel::NameRole).toString() == QStringLiteral("f2.txt"))
            fileIdx = idx;
    }
    QVERIFY(fileIdx.isValid());
    icon->selectionModel()->clearSelection();
    icon->selectionModel()->select(fileIdx, QItemSelectionModel::ClearAndSelect);
    icon->setCurrentIndex(fileIdx);
    icon->setFocus();
    QTest::qWait(50);

    QAction *renameAction = findActionByShortcut(&w, QKeySequence(Qt::Key_F2));
    QVERIFY(renameAction);
    QVERIFY(renameAction->isEnabled());

    QTest::keyClick(icon, Qt::Key_F2);
    QTest::qWait(80);

    for (QWidget *widget : QApplication::topLevelWidgets()) {
        QVERIFY2(!qobject_cast<QInputDialog *>(widget),
                 "F2 must rename inline without showing a dialog");
    }
    QLineEdit *editor = icon->findChild<QLineEdit *>();
    QVERIFY2(editor, "F2 did not open an inline editor");
    QCOMPARE(editor->text(), QStringLiteral("f2.txt"));
    QCOMPARE(editor->selectedText(), QStringLiteral("f2"));
    QTest::keyClicks(editor, QStringLiteral("f2-renamed"));
    QCOMPARE(editor->text(), QStringLiteral("f2-renamed.txt"));
    editor->selectAll();
    QTest::keyClicks(editor, QStringLiteral("f2-renamed"));
    QCOMPARE(editor->text(), QStringLiteral("f2-renamed.txt"));
    QTest::keyClick(editor, Qt::Key_Return);
    QTest::qWait(300);

    QVERIFY2(QFileInfo::exists(td.path() + QStringLiteral("/f2-renamed.txt")),
             "F2 did not rename the selected item");
}

void GuiRepro::shiftDeleteRemovesSelectedItem()
{
    QTemporaryDir td;
    QVERIFY(td.isValid());
    writeFile(td.path() + QStringLiteral("/shift-delete.txt"), "data");

    MainWindow w(QUrl::fromLocalFile(td.path()));
    w.show();
    QVERIFY(QTest::qWaitForWindowExposed(&w));
    w.activateWindow();
    auto *model = w.findChild<DirectoryModel *>();
    QVERIFY(model);
    waitForModel(model);
    auto *icon = w.findChild<IconView *>();
    QVERIFY(icon);

    QModelIndex fileIdx;
    for (int i = 0; i < model->rowCount(); ++i) {
        const QModelIndex idx = model->index(i, 0);
        if (idx.data(DirectoryModel::NameRole).toString() == QStringLiteral("shift-delete.txt"))
            fileIdx = idx;
    }
    QVERIFY(fileIdx.isValid());
    icon->selectionModel()->clearSelection();
    icon->selectionModel()->select(fileIdx, QItemSelectionModel::ClearAndSelect);
    icon->setCurrentIndex(fileIdx);
    icon->setFocus();
    QTest::qWait(50);

    const QKeySequence sequence(Qt::ShiftModifier | Qt::Key_Delete);
    QAction *deleteAction = findActionByShortcut(&w, sequence);
    QVERIFY(deleteAction);
    QVERIFY(deleteAction->isEnabled());

    QTimer::singleShot(0, [&]() {
        const QList<QWidget *> windows = QApplication::topLevelWidgets();
        for (QWidget *widget : windows) {
            auto *dialog = qobject_cast<HiveDialog *>(widget);
            if (!dialog)
                continue;
            QVERIFY(dialog->windowFlags() & Qt::FramelessWindowHint);
            QVERIFY(dialog->findChild<QWidget *>(QStringLiteral("hiveDialogTitle")) != nullptr);
            auto *box = dialog->findChild<QDialogButtonBox *>(QStringLiteral("hiveDialogButtons"));
            QVERIFY(box != nullptr);
            if (QAbstractButton *yes = box->button(QDialogButtonBox::Yes))
                yes->click();
            else
                dialog->done(HiveMessageBox::Yes);
            return;
        }
    });
    QTest::keyClick(icon, Qt::Key_Delete, Qt::ShiftModifier);
    QTest::qWait(300);

    QVERIFY2(!QFileInfo::exists(td.path() + QStringLiteral("/shift-delete.txt")),
             "Shift+Delete did not permanently remove the selected item");
}

void GuiRepro::zoomButtonReflectsMaximizedState()
{
    QTemporaryDir td; QVERIFY(td.isValid());
    MainWindow w(QUrl::fromLocalFile(td.path()));
    w.showNormal();
    QVERIFY(QTest::qWaitForWindowExposed(&w));

    auto *button = w.findChild<bos::WindowButton *>(QStringLiteral("zoomButton"));
    QVERIFY(button);
    QCOMPARE(button->toolTip(), QStringLiteral("Maximize"));
    QCOMPARE(button->accessibleName(), QStringLiteral("Maximize"));
    QVERIFY(!button->isMaximized());

    w.showMaximized();
    for (int i = 0; i < 50 && !w.isMaximized(); ++i)
        QTest::qWait(20);
    QVERIFY(w.isMaximized());
    QVERIFY(button->isMaximized());
    QCOMPARE(button->toolTip(), QStringLiteral("Restore"));
    QCOMPARE(button->accessibleName(), QStringLiteral("Restore"));

    w.showNormal();
    for (int i = 0; i < 50 && w.isMaximized(); ++i)
        QTest::qWait(20);
    QVERIFY(!w.isMaximized());
    QVERIFY(!button->isMaximized());
    QCOMPARE(button->toolTip(), QStringLiteral("Maximize"));
    QCOMPARE(button->accessibleName(), QStringLiteral("Maximize"));
}

void GuiRepro::locationBarCtrlLAndEscape()
{
    QTemporaryDir td; QVERIFY(td.isValid());
    QDir(td.path()).mkpath(QStringLiteral("Documents"));

    MainWindow w(QUrl::fromLocalFile(td.path()));
    w.show();
    QVERIFY(QTest::qWaitForWindowExposed(&w));
    w.setViewMode(1);
    auto *list = w.findChild<ListView *>();
    QVERIFY(list);
    list->setFocus();
    QTest::qWait(30);

    QTest::keyClick(list, Qt::Key_L, Qt::ControlModifier);
    auto *editor = w.findChild<QLineEdit *>(QStringLiteral("pathEditor"));
    QVERIFY(editor);
    QTRY_VERIFY(editor->isVisible());
    QVERIFY(w.m_breadcrumb->isEditing());
    QCOMPARE(editor->text(), QDir::cleanPath(td.path()));
    QVERIFY(editor->hasSelectedText());
    QCOMPARE(editor->selectedText(), editor->text());

    QTest::keyClick(editor, Qt::Key_Escape);
    QTest::qWait(30);
    QVERIFY(!editor->isVisible());
    QVERIFY(!w.m_breadcrumb->isEditing());
    QCOMPARE(w.m_current, QUrl::fromLocalFile(QDir::cleanPath(td.path())));

    // Klik area kosong di kanan segmen terakhir juga membuka editor.
    auto *crumbPage = w.findChild<QWidget *>(QStringLiteral("crumbPage"));
    QVERIFY(crumbPage);
    QTest::mouseClick(crumbPage, Qt::LeftButton, Qt::NoModifier,
                      QPoint(crumbPage->width() - 4, crumbPage->height() / 2));
    QTRY_VERIFY(editor->isVisible());
    QVERIFY(w.m_breadcrumb->isEditing());

    // Ctrl+L saat editor sudah aktif tetap harus memilih ulang seluruh path.
    editor->deselect();
    editor->setCursorPosition(0);
    QTest::keyClick(editor, Qt::Key_L, Qt::ControlModifier);
    QVERIFY(editor->hasSelectedText());
    QCOMPARE(editor->selectedText(), editor->text());
}

void GuiRepro::locationBarNavigatesFoldersFilesAndHistory()
{
    QTemporaryDir td; QVERIFY(td.isValid());
    QDir(td.path()).mkpath(QStringLiteral("Documents"));
    writeFile(td.path() + QStringLiteral("/note.txt"), "note");

    MainWindow w(QUrl::fromLocalFile(td.path()));
    w.show();
    QVERIFY(QTest::qWaitForWindowExposed(&w));
    auto *icon = w.findChild<IconView *>();
    QVERIFY(icon);
    icon->setFocus();
    QTest::qWait(30);

    QTest::keyClick(icon, Qt::Key_L, Qt::ControlModifier);
    auto *editor = w.findChild<QLineEdit *>(QStringLiteral("pathEditor"));
    QVERIFY(editor);
    QTRY_VERIFY(editor->isVisible());

    const QUrl root = QUrl::fromLocalFile(QDir::cleanPath(td.path()));
    const QUrl documents = QUrl::fromLocalFile(QDir::cleanPath(td.path() + QStringLiteral("/Documents")));
    editor->setText(documents.toLocalFile());
    QTest::keyClick(editor, Qt::Key_Return);
    QTRY_COMPARE(w.m_current, documents);
    QVERIFY(!editor->isVisible());
    QVERIFY(!w.m_backStack.isEmpty());

    w.goBack();
    QCOMPARE(w.m_current, root);
    w.goForward();
    QCOMPARE(w.m_current, documents);

    w.focusAddressOrSearch();
    QVERIFY(editor->isVisible());
    const QUrl file = QUrl::fromLocalFile(QDir::cleanPath(td.path() + QStringLiteral("/note.txt")));
    editor->setText(file.toString());
    QTest::keyClick(editor, Qt::Key_Return);
    QTRY_COMPARE(w.m_current, root);
    QVERIFY(!editor->isVisible());

    auto *model = w.findChild<DirectoryModel *>();
    QVERIFY(model);
    const QModelIndex index = model->indexForUrl(file);
    QVERIFY(index.isValid());
    QVERIFY(icon->selectionModel()->isSelected(index));
    QCOMPARE(icon->currentIndex(), index);

    // Path relatif diresolusi terhadap folder yang sedang dibuka.
    w.openLocation(QStringLiteral("Documents"));
    QTRY_COMPARE(w.m_current, documents);

    // Mode kolom juga harus menyorot file yang dituju setelah membuka induknya.
    w.setViewMode(2);
    QTest::qWait(30);
    w.openLocation(file.toString());
    QTRY_COMPARE(w.m_current, root);
    QVERIFY(w.m_columnsView->selectedUrls().contains(file));
}

void GuiRepro::locationBarInvalidStaysEditing()
{
    QTemporaryDir td; QVERIFY(td.isValid());
    MainWindow w(QUrl::fromLocalFile(td.path()));
    w.show();
    QVERIFY(QTest::qWaitForWindowExposed(&w));
    const QUrl root = QUrl::fromLocalFile(QDir::cleanPath(td.path()));

    w.focusAddressOrSearch();
    auto *editor = w.findChild<QLineEdit *>(QStringLiteral("pathEditor"));
    QVERIFY(editor);
    QTRY_VERIFY(editor->isVisible());
    editor->setText(td.path() + QStringLiteral("/missing-entry"));
    QTest::keyClick(editor, Qt::Key_Return);
    QTest::qWait(50);

    QVERIFY(editor->isVisible());
    QVERIFY(w.m_breadcrumb->isEditing());
    QVERIFY(editor->property("invalid").toBool());
    QCOMPARE(w.m_current, root);

    QTest::keyClick(editor, Qt::Key_Escape);
    QTest::qWait(30);
    QVERIFY(!editor->isVisible());
    QVERIFY(!w.m_breadcrumb->isEditing());
    QCOMPARE(w.m_current, root);
}

void GuiRepro::locationBarTabAndCompleterClick()
{
    QTemporaryDir td; QVERIFY(td.isValid());
    QDir(td.path()).mkpath(QStringLiteral("Documents"));
    MainWindow w(QUrl::fromLocalFile(td.path()));
    w.show();
    QVERIFY(QTest::qWaitForWindowExposed(&w));

    w.focusAddressOrSearch();
    auto *editor = w.findChild<QLineEdit *>(QStringLiteral("pathEditor"));
    QVERIFY(editor);
    QTRY_VERIFY(editor->isVisible());
    auto *completer = editor->completer();
    QVERIFY(completer);

    const QString prefix = QDir::cleanPath(td.path()) + QStringLiteral("/Doc");
    const QString documents = QDir::cleanPath(td.path() + QStringLiteral("/Documents"));
    editor->setText(prefix);
    QTRY_VERIFY_WITH_TIMEOUT(completer->completionCount() > 0, 3000);
    QTest::keyClick(editor, Qt::Key_Tab);
    QCOMPARE(editor->text(), documents + QLatin1Char('/'));

    editor->setText(prefix);
    QAbstractItemView *popup = completer->popup();
    QVERIFY(popup);
    QTRY_VERIFY_WITH_TIMEOUT(popup->isVisible() && popup->model()->rowCount() > 0, 3000);
    const QModelIndex first = popup->model()->index(0, 0);
    const QRect firstRect = popup->visualRect(first);
    QTest::mouseClick(popup->viewport(), Qt::LeftButton, Qt::NoModifier, firstRect.center());
    QTest::qWait(50);

    QVERIFY(w.m_breadcrumb->isEditing());
    QVERIFY(editor->isVisible());
}

QTEST_MAIN(GuiRepro)
#include "gui_repro.moc"
