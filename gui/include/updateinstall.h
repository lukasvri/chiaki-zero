// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#pragma once

#include <QByteArray>
#include <QDeadlineTimer>
#include <QJsonObject>
#include <QLockFile>
#include <QObject>
#include <QProcess>
#include <QString>
#include <QStringList>
#include <QUrl>

#include <memory>

class QTimer;
class QWindow;

// The parts of the updater that work without network, QML and settings. AppUpdater puts them together.

/** The package of a release, as GitHub describes it. */
struct UpdateAsset
{
	QString name;
	QUrl url;
	QByteArray sha256; // hex
	qint64 size = 0;
	bool isValid() const { return url.isValid(); }
};

bool IsAllowedDownloadUrl(const QUrl &url);
/** Finds the complete Windows package in a release. @return false with a sentence for the player in why. */
bool SelectUpdateAsset(const QJsonObject &release, UpdateAsset *out, QString *why);
bool DownloadMatches(const UpdateAsset &asset, qint64 size, const QByteArray &sha256_hex);

/**
 * The folder the app runs from, while an update replaces the files in it.
 *
 * .update-staging       download and unpacked package, the only folder that is ever deleted as a whole
 * previous-version.new  files of the version being replaced. Its manifest.json is written before the first file moves,
 *                       so that an update that stopped halfway can be undone.
 * previous-version      the same after the new version has started
 */
class UpdateFolder
{
	public:
		explicit UpdateFolder(const QString &install_dir);

		/** Only one running copy of the app may change the folder. Held until Unlock() or destruction. */
		bool Lock();
		void Unlock();
		/** After Lock() failed: whether another running copy is the reason, and not a folder that can't be changed. */
		bool LockedByOther() const;

		/** Whether files can really be created, renamed and deleted here and this is an unzipped release. */
		bool AcceptsUpdates(QString *why) const;

		QString StagingDir() const;
		bool CreateStaging();
		bool ClearStaging();
		/** The one folder in unpacked_dir with a complete app in it, "" if there is none. */
		static QString FindPackage(const QString &unpacked_dir);

		/**
		 * Moves every file of package_dir into the folder. The ones it replaces, and those that only the old version has
		 * (by its package-files.txt), go to previous-version.new.
		 * All or nothing: after a failure the folder is as before, unless why says otherwise.
		 * @param exe_name what the player calls the running chiaki.exe
		 */
		bool Swap(const QString &package_dir, const QString &exe_name, const QString &old_version, QString *why);
		/** Puts back what previous-version.new holds. Can be repeated after a failure or a crash. */
		bool Undo(QString *why);
		enum class Recovery { NotNeeded, Undone, Failed, Busy };
		/**
		 * For the next start after a swap or an undo that was interrupted. running_version is the version that starts now.
		 * Takes the lock. Busy: another copy holds it, so the files are being replaced right now.
		 */
		Recovery Recover(const QString &running_version, QString *why);
		/** A swap or an undo started and did not finish. */
		bool SwapUnfinished() const;
		/** Makes previous-version.new the only previous version and removes the download. @return true if nothing is left to do. */
		bool Finish();

		/** Written by the new version once its main window is up, read by the old one that waits for it. */
		QString StartedFile() const;

	private:
		bool KeepPreviousVersion();

		QString install_dir;
		std::unique_ptr<QLockFile> lock;
};

/** Sets up `exe --check-start`, with only the DLLs beside exe and those of Windows to load. */
void PrepareStartCheck(QProcess *process, const QString &exe);
/** Whether it ended well and is the version the release says it is. */
bool StartCheckPassed(QProcess *process, const QString &release_tag);
/** Starts the process so that a missing DLL ends it instead of opening a dialog that waits for the player. */
void StartWithoutDllDialog(QProcess *process);

/** Starts the new version and waits until it reports that it is up. */
class UpdateTrial : public QObject
{
	Q_OBJECT

	public:
		explicit UpdateTrial(const QString &started_file, QObject *parent = nullptr);
		~UpdateTrial() override;
		/** @return false if the process could not be started; finished() does not follow then. */
		bool Start(QProcess *process, int timeout_ms);
		qint64 Pid() const { return pid; }

	signals:
		/** If not ok the process has ended: by itself, or stopped here because it never reported. */
		void finished(bool ok);

	private:
		void Poll();

		QString started_file;
		QTimer *timer;
		qint64 pid = 0;
		QDeadlineTimer deadline;
		void *handle = nullptr;
};

#ifdef Q_OS_WIN
/** Full path of this exe. Also works before there is an application object. */
QString AppExePath();
/** Shows version in Windows' "Installed apps", if the entry there (a key in HKEY_CURRENT_USER) is about install_dir. */
void UpdateInstalledVersion(const QString &entry_key, const QString &install_dir, const QString &version);
#endif

/**
 * What the app is started with after an update, from its arguments without the exe. The `stream` command is left out:
 * the player pressed a button on the home screen and did not ask for another stream.
 */
QStringList UpdateRestartArguments(const QStringList &arguments);

/** Environment variables between the old and the new version. Each applies to one run and is removed when read. */
extern const char *const UPDATE_TRIAL_ENV;  // the old version waits for StartedFile()
extern const char *const UPDATE_NOTICE_ENV; // text to show after the start

/**
 * To call first thing in main(): undoes an update that was interrupted.
 * @return true if this process has to exit now, because the restored version was started or another copy is updating
 */
bool RecoverInterruptedUpdate(int argc, char *argv[]);
/** Whether the old version waits for WatchUpdateStart(). Call once, before the window: processes started later must not see it. */
bool TakeUpdateTrial();
/** Reports to the old version once the window is up, then cleans up after the update. */
void WatchUpdateStart(QWindow *window, bool trial);
/** To call before this process replaces itself with another one, so that the old version does not go back meanwhile. */
void ReportUpdateStarted();

bool UpdateInstallSelfTest();
