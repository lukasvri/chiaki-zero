// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#include "updateinstall.h"
#include "restartenv.h"

#include <chiaki/log.h>

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDateTime>
#include <QDeadlineTimer>
#include <QDir>
#include <QDirIterator>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLoggingCategory>
#include <QMap>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSet>
#include <QSettings>
#include <QTemporaryDir>
#include <QThread>
#include <QTimer>
#include <QWindow>

#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <memory>

#ifdef Q_OS_WIN
#include <windows.h>
#endif

Q_DECLARE_LOGGING_CATEGORY(chiakiGui)

const char *const UPDATE_TRIAL_ENV = "CHIAKI_UPDATE_TRIAL";
const char *const UPDATE_NOTICE_ENV = "CHIAKI_UPDATE_NOTICE";

namespace
{
constexpr qint64 max_download_bytes = 250LL * 1024 * 1024;
constexpr int busy_wait_ms = 2000;       // antivirus programs hold new files for a moment
constexpr int busy_wait_total_ms = 10000; // for all files of one swap

const QString staging_name = QStringLiteral(".update-staging");
const QString previous_name = QStringLiteral("previous-version");
const QString previous_new_name = QStringLiteral("previous-version.new");
const QString manifest_name = QStringLiteral("manifest.json");
const QString file_list_name = QStringLiteral("package-files.txt"); // made by scripts/package-windows-x64.sh
#ifdef Q_OS_WIN
// Made by the installer, with the AppId in scripts/chiaki-zero.iss
const QString uninstall_entry = QStringLiteral("Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\{2AD572BF-89A3-4327-A471-14C8AD8E9C7F}_is1");
#endif

int moves_until_cut = -1; // self-test only: files that still move before the "power cut"
QString trial_report;     // file to write once this version is up, "" if nobody waits for it

QString Tr(const char *text)
{
	return QCoreApplication::translate("AppUpdater", text);
}

struct Manifest
{
	enum class State
	{
		Moving,   // the swap has begun
		Complete, // every file was moved
		Undoing,  // it was complete, but the old version has to come back
	};
	QString version;
	State state = State::Moving;
	QStringList replaced; // files of the old version, now in the folder of the manifest, the exe last
	QStringList added;    // files the old version did not have
};
const QStringList manifest_states { QStringLiteral("moving"), QStringLiteral("complete"), QStringLiteral("undoing") };

// The manifest is a file like any other, so don't let it lead out of the folder
bool IsInside(const QString &rel)
{
	return !rel.isEmpty() && QDir::isRelativePath(rel) && !rel.contains(QLatin1Char(':')) && !rel.contains(QLatin1Char('\\'))
		&& QDir::cleanPath(rel) == rel && rel != QLatin1String("..") && !rel.startsWith(QLatin1String("../"));
}

bool ReadManifest(const QString &dir, Manifest *out)
{
	QFile file(QDir(dir).filePath(manifest_name));
	if(!file.open(QIODevice::ReadOnly))
		return false;
	const QJsonObject obj = QJsonDocument::fromJson(file.readAll()).object();
	const qsizetype state = manifest_states.indexOf(obj.value(QStringLiteral("state")).toString());
	if(state < 0)
		return false;
	out->version = obj.value(QStringLiteral("version")).toString();
	out->state = Manifest::State(state);
	auto read = [&obj](const char *key, QStringList *list) {
		for(const QJsonValue &v : obj.value(QLatin1String(key)).toArray())
		{
			if(!IsInside(v.toString()))
				return false;
			list->append(v.toString());
		}
		return true;
	};
	return read("replaced", &out->replaced) && read("added", &out->added);
}

bool WriteManifest(const QString &dir, const Manifest &m)
{
	QSaveFile file(QDir(dir).filePath(manifest_name)); // the old one stays whole until the new one is on disk
	if(!file.open(QIODevice::WriteOnly))
		return false;
	file.write(QJsonDocument(QJsonObject {
		{ QStringLiteral("version"), m.version },
		{ QStringLiteral("state"), manifest_states.at(qsizetype(m.state)) },
		{ QStringLiteral("replaced"), QJsonArray::fromStringList(m.replaced) },
		{ QStringLiteral("added"), QJsonArray::fromStringList(m.added) },
	}).toJson());
	return file.commit();
}

// Also the temporary files that a crash in WriteManifest() leaves
void RemoveManifest(const QString &dir)
{
	for(const QString &name : QDir(dir).entryList({ manifest_name, manifest_name + QStringLiteral(".??????") }, QDir::Files | QDir::Hidden))
		QFile::remove(QDir(dir).filePath(name));
}

#ifdef Q_OS_WIN
// With the prefix Windows also takes paths longer than 260 characters
std::wstring NativePath(const QString &path)
{
	const QString native = QDir::toNativeSeparators(QDir::cleanPath(path));
	if(native.startsWith(QLatin1String("\\\\")))
		return (QStringLiteral("\\\\?\\UNC\\") + native.mid(2)).toStdWString();
	return (QStringLiteral("\\\\?\\") + native).toStdWString();
}
#endif

// Moves within the folder. Never replaces anything, and never falls back to copying like QFile::rename():
// a half copied file could not be undone.
bool Move(const QString &from, const QString &to, const QDeadlineTimer &total, QString *why)
{
	if(moves_until_cut == 0)
		return false;
	if(moves_until_cut > 0)
		moves_until_cut--;
	QDir().mkpath(QFileInfo(to).absolutePath());
#ifdef Q_OS_WIN
	const std::wstring wfrom = NativePath(from), wto = NativePath(to);
	const QDeadlineTimer own(busy_wait_ms);
	while(!MoveFileExW(wfrom.c_str(), wto.c_str(), 0))
	{
		const DWORD err = GetLastError();
		if((err == ERROR_SHARING_VIOLATION || err == ERROR_ACCESS_DENIED) && !own.hasExpired() && !total.hasExpired())
		{
			QThread::msleep(100);
			continue;
		}
		if(why && why->isEmpty())
			*why = QStringLiteral("%1: %2").arg(QFileInfo(from).fileName(), qt_error_string(int(err)).trimmed());
		return false;
	}
	return true;
#else
	Q_UNUSED(total);
	std::error_code err;
	if(QFileInfo::exists(to))
		err = std::make_error_code(std::errc::file_exists);
	else
		std::filesystem::rename(from.toStdString(), to.toStdString(), err);
	if(err && why && why->isEmpty())
		*why = QStringLiteral("%1: %2").arg(QFileInfo(from).fileName(), QString::fromStdString(err.message()));
	return !err;
#endif
}

// Removes the folders the files were in, deepest first and only if they are empty
void RemoveEmptyFolders(const QString &dir, const QStringList &files)
{
	QSet<QString> folders;
	for(const QString &rel : files)
	{
		for(QString f = QFileInfo(rel).path(); f != QLatin1String("."); f = QFileInfo(f).path())
			folders.insert(f);
	}
	QStringList sorted(folders.begin(), folders.end());
	std::sort(sorted.begin(), sorted.end(), [](const QString &a, const QString &b) { return a.size() > b.size(); });
	for(const QString &f : sorted)
		QDir().rmdir(QDir(dir).filePath(f));
	QDir().rmdir(dir);
}

bool IsLink(const QFileInfo &info)
{
	return info.isSymLink() || info.isJunction();
}

// Removes dir and the folders in it, as far as there are no files in them
void RemoveIfNoFiles(const QString &dir)
{
	for(const QFileInfo &sub : QDir(dir).entryInfoList(QDir::Dirs | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot))
	{
		if(!IsLink(sub))
			RemoveIfNoFiles(sub.filePath());
	}
	QDir().rmdir(dir);
}

QString DatedName(const QString &dir)
{
	return dir + QDateTime::currentDateTime().toString(QStringLiteral("-yyyyMMdd-HHmmss"));
}
}

bool IsAllowedDownloadUrl(const QUrl &url)
{
	if(!url.isValid() || url.scheme() != QLatin1String("https"))
		return false;
	const QString host = url.host().toLower();
	return host == QLatin1String("github.com")
		|| host == QLatin1String("api.github.com")
		|| host.endsWith(QLatin1String(".githubusercontent.com"));
}

bool SelectUpdateAsset(const QJsonObject &release, UpdateAsset *out, QString *why)
{
	*out = {};
	for(const QJsonValue &v : release.value(QStringLiteral("assets")).toArray())
	{
		const QJsonObject a = v.toObject();
		// Never the bare chiaki.exe: a new exe beside the old DLLs may not start
		if(a.value(QStringLiteral("name")).toString() != QLatin1String("Chiaki-Zero-Windows-x64.zip")
			|| a.value(QStringLiteral("state")).toString() != QLatin1String("uploaded"))
			continue;
		UpdateAsset asset;
		asset.name = a.value(QStringLiteral("name")).toString();
		asset.url = QUrl(a.value(QStringLiteral("browser_download_url")).toString());
		asset.size = a.value(QStringLiteral("size")).toInteger();
		static const QRegularExpression digest(QStringLiteral("^sha256:([0-9a-f]{64})$"));
		const auto match = digest.match(a.value(QStringLiteral("digest")).toString());
		if(!IsAllowedDownloadUrl(asset.url) || !match.hasMatch() || asset.size <= 0 || asset.size > max_download_bytes)
		{
			*why = Tr("Its download can't be verified, so it can't be installed from here.");
			return false;
		}
		asset.sha256 = match.captured(1).toLatin1();
		*out = asset;
		return true;
	}
	*why = Tr("This release has no package that can be installed from here.");
	return false;
}

bool DownloadMatches(const UpdateAsset &asset, qint64 size, const QByteArray &sha256_hex)
{
	return asset.isValid() && size == asset.size && sha256_hex == asset.sha256;
}

UpdateFolder::UpdateFolder(const QString &install_dir)
	: install_dir(QDir(install_dir).absolutePath())
{
}

bool UpdateFolder::Lock()
{
	if(lock)
		return true;
	auto l = std::make_unique<QLockFile>(QDir(install_dir).filePath(QStringLiteral(".update.lock")));
	l->setStaleLockTime(0); // an update may take long; the lock of a crashed process is still recognised
	if(!l->tryLock(0))
		return false;
	lock = std::move(l);
	return true;
}

void UpdateFolder::Unlock()
{
	lock.reset();
}

bool UpdateFolder::LockedByOther() const
{
#ifdef Q_OS_WIN
	// QLockFile reports a lock that is held and a folder that can't be written to as the same error. But the one who
	// holds the lock has the file open for writing, and only then does Windows refuse to open it without sharing that.
	const HANDLE file = CreateFileW(NativePath(QDir(install_dir).filePath(QStringLiteral(".update.lock"))).c_str(),
		GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
	if(file == INVALID_HANDLE_VALUE)
		return GetLastError() == ERROR_SHARING_VIOLATION;
	CloseHandle(file);
#endif
	return false;
}

bool UpdateFolder::AcceptsUpdates(QString *why) const
{
	const QDir dir(install_dir);
	if(!dir.exists(QStringLiteral("Qt6Core.dll")))
	{
		*why = Tr("This copy was not unzipped from a release, so it can't update itself.");
		return false;
	}
	// Try it: the permissions Windows reports say little about Program Files, network drives and protected folders
	const QString from = dir.filePath(QStringLiteral(".update-probe-%1").arg(QCoreApplication::applicationPid()));
	const QString to = from + QStringLiteral("-moved");
	QFile probe(from);
	bool ok = probe.open(QIODevice::WriteOnly);
	probe.close();
	if(ok)
	{
		ok = Move(from, to, QDeadlineTimer(busy_wait_ms), nullptr);
		ok = QFile::remove(ok ? to : from) && ok;
	}
	if(!ok)
		*why = Tr("Windows does not let the app change its own folder, so it can't update itself.");
	return ok;
}

QString UpdateFolder::StagingDir() const
{
	return QDir(install_dir).filePath(staging_name);
}

bool UpdateFolder::CreateStaging()
{
	return ClearStaging() && QDir().mkpath(StagingDir());
}

bool UpdateFolder::ClearStaging()
{
	const QFileInfo info(StagingDir());
	if(IsLink(info))
		return false; // not ours, and what it points to even less
	return !info.exists() || QDir(StagingDir()).removeRecursively();
}

QString UpdateFolder::StartedFile() const
{
	return QDir(StagingDir()).filePath(QStringLiteral("started"));
}

QString UpdateFolder::FindPackage(const QString &unpacked_dir)
{
	const QFileInfoList top = QDir(unpacked_dir).entryInfoList(QDir::AllEntries | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot);
	if(top.size() != 1 || !top.first().isDir() || IsLink(top.first()))
		return {};
	const QDir package(top.first().absoluteFilePath());
	for(const char *file : { "chiaki.exe", "Qt6Core.dll", "platforms/qwindows.dll" })
	{
		if(!QFileInfo(package.filePath(QLatin1String(file))).isFile())
			return {};
	}
	for(const QString &own : { staging_name, previous_name, previous_new_name })
	{
		if(package.exists(own))
			return {};
	}
	QDirIterator it(package.path(), QDir::AllEntries | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot, QDirIterator::Subdirectories);
	while(it.hasNext())
	{
		it.next();
		if(IsLink(it.fileInfo()))
			return {};
	}
	return package.path();
}

bool UpdateFolder::SwapUnfinished() const
{
	Manifest m;
	return ReadManifest(QDir(install_dir).filePath(previous_new_name), &m) && m.state != Manifest::State::Complete;
}

bool UpdateFolder::Swap(const QString &package_dir, const QString &exe_name, const QString &old_version, QString *why)
{
	const QDir install(install_dir), package(package_dir), previous(install.filePath(previous_new_name));
	const QString package_exe = QStringLiteral("chiaki.exe");
	if(package_dir.isEmpty() || !package.exists(package_exe))
	{
		*why = Tr("The update could not be unpacked. Nothing was changed.");
		return false;
	}
	QString ignored;
	if((SwapUnfinished() && !Undo(&ignored)) || !KeepPreviousVersion() || previous.exists())
	{
		*why = Tr("An earlier update is not finished. Restart the app and try again.");
		return false;
	}

	Manifest m;
	m.version = old_version;
	QStringList files; // in the package
	QDirIterator it(package.path(), QDir::Files | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot, QDirIterator::Subdirectories);
	while(it.hasNext())
		files.append(package.relativeFilePath(it.next()));
	files.removeOne(package_exe);
	// Files that only the old version has go with it, or they would stay for good. Its list names them.
	QSet<QString> in_package { package_exe }, dropped;
	for(const QString &rel : files)
		in_package.insert(rel.toLower());
	QFile list(install.filePath(file_list_name));
	if(list.open(QIODevice::ReadOnly))
	{
		for(const QString &line : QString::fromUtf8(list.readAll()).split(QLatin1Char('\n')))
		{
			const QString rel = line.trimmed();
			if(!IsInside(rel) || in_package.contains(rel.toLower()) || !QFileInfo(install.filePath(rel)).isFile())
				continue;
			in_package.insert(rel.toLower());
			dropped.insert(rel);
			files.append(rel);
		}
		list.close(); // it is about to be moved
	}
	// The old version undoes an interrupted swap when it starts. For that it needs the DLLs beside it, but no plugins
	// and no QML, so the files it can't start without come last and quickly after each other.
	std::stable_partition(files.begin(), files.end(), [](const QString &rel) { return rel.contains(QLatin1Char('/')); });
	files.append(package_exe);
	auto installed = [&](const QString &rel) { return rel == package_exe ? exe_name : rel; };
	for(const QString &rel : files)
		(install.exists(installed(rel)) ? m.replaced : m.added).append(installed(rel));

	if(!QDir().mkpath(previous.path()) || !WriteManifest(previous.path(), m))
	{
		RemoveManifest(previous.path());
		QDir().rmdir(previous.path());
		*why = Tr("The update could not be prepared in the app's folder.");
		return false;
	}

	const QDeadlineTimer total(busy_wait_total_ms);
	why->clear();
	bool ok = true;
	for(const QString &rel : files)
	{
		const QString target = installed(rel);
		ok = (!install.exists(target) || Move(install.filePath(target), previous.filePath(target), total, why))
			&& (dropped.contains(rel) || Move(package.filePath(rel), install.filePath(target), total, why));
		if(!ok)
			break;
	}
	if(moves_until_cut == 0 && !ok)
		return false;
	if(ok)
	{
		m.state = Manifest::State::Complete;
		ok = WriteManifest(previous.path(), m);
		if(!ok)
			*why = manifest_name;
	}
	if(ok)
	{
		RemoveEmptyFolders(install_dir, dropped.values());
		return true;
	}

	const QString reason = *why;
	QString undo_why;
	if(Undo(&undo_why))
		*why = Tr("A file could not be replaced, so nothing was changed. %1").arg(reason);
	else
		*why = Tr("The update failed halfway and could not be undone (%1). Run the latest Chiaki-Zero-Setup.exe, or unzip the latest zip over the folder of a portable copy.").arg(undo_why);
	return false;
}

bool UpdateFolder::Undo(QString *why)
{
	const QDir install(install_dir), previous(install.filePath(previous_new_name));
	Manifest m;
	if(!ReadManifest(previous.path(), &m))
	{
		*why = manifest_name;
		return false;
	}
	if(m.state == Manifest::State::Complete)
	{
		// From here on the files are of two versions, and the next start has to know
		m.state = Manifest::State::Undoing;
		if(!WriteManifest(previous.path(), m))
		{
			*why = manifest_name;
			return false;
		}
	}
	// The new files go aside, because Windows does not delete or replace files that are in use
	QString aside;
	for(int i = 0; aside.isEmpty() || QFileInfo::exists(aside); i++)
		aside = QDir(StagingDir()).filePath(QStringLiteral("undone-%1").arg(i));

	// What is on disk decides, not how far the swap or an earlier undo came
	const QDeadlineTimer total(busy_wait_total_ms);
	why->clear();
	bool ok = true;
	for(auto rel = m.replaced.crbegin(); rel != m.replaced.crend(); rel++)
	{
		if(!previous.exists(*rel))
			continue; // never moved, or already back
		if((!install.exists(*rel) || Move(install.filePath(*rel), QDir(aside).filePath(*rel), total, why))
			&& Move(previous.filePath(*rel), install.filePath(*rel), total, why))
			continue;
		if(rel == m.replaced.crbegin())
			return false; // the new exe must not get the old DLLs
		ok = false;
	}
	for(const QString &rel : m.added)
	{
		if(install.exists(rel) && !Move(install.filePath(rel), QDir(aside).filePath(rel), total, why))
			ok = false;
	}
	if(!ok)
		return false;
	for(const QString &rel : m.added)
	{
		for(QString f = QFileInfo(rel).path(); f != QLatin1String("."); f = QFileInfo(f).path())
			QDir().rmdir(install.filePath(f)); // only if empty
	}
	// The manifest goes last, so that an undo that stops before that is done again
	RemoveIfNoFiles(previous.path());
	if(!Move(previous.filePath(manifest_name), QDir(aside).filePath(manifest_name), total, why))
		return false;
	RemoveManifest(previous.path());
	RemoveIfNoFiles(previous.path()); // KeepPreviousVersion() tries again if another program is looking into it
	return true;
}

UpdateFolder::Recovery UpdateFolder::Recover(const QString &running_version, QString *why)
{
	const QString previous = QDir(install_dir).filePath(previous_new_name);
	Manifest m;
	if(!SwapUnfinished())
		return Recovery::NotNeeded;
	if(!Lock())
	{
		if(LockedByOther())
			return Recovery::Busy;
		*why = QStringLiteral(".update.lock");
		return Recovery::Failed;
	}
	if(!ReadManifest(previous, &m) || m.state == Manifest::State::Complete)
		return Recovery::NotNeeded; // another copy has just finished
	// The exe is the first to go back, so while it is still here the folder has the new version only
	const bool undo_pending = m.state == Manifest::State::Undoing && !m.replaced.isEmpty() && QDir(previous).exists(m.replaced.last());
	if(m.version != running_version && !undo_pending)
	{
		// The exe moves last, so everything was moved, or the player unzipped a release over the folder.
		// Undoing would mix two versions.
		m.state = Manifest::State::Complete;
		return WriteManifest(previous, m) ? Recovery::NotNeeded : Recovery::Failed;
	}
	return Undo(why) ? Recovery::Undone : Recovery::Failed;
}

bool UpdateFolder::Finish()
{
	return KeepPreviousVersion() && ClearStaging();
}

bool UpdateFolder::KeepPreviousVersion()
{
	const QDir install(install_dir);
	const QString previous = install.filePath(previous_name), previous_new = install.filePath(previous_new_name);
	Manifest m;
	if(ReadManifest(previous_new, &m))
	{
		if(m.state != Manifest::State::Complete)
			return false;
		Manifest older;
		if(ReadManifest(previous, &older))
		{
			bool removed = true;
			for(const QString &rel : older.replaced)
			{
				const QString path = QDir(previous).filePath(rel);
				removed = (!QFileInfo::exists(path) || QFile::remove(path)) && removed;
			}
			if(!removed)
				return false;
			RemoveManifest(previous);
			RemoveEmptyFolders(previous, older.replaced);
		}
		// Files that we did not put there are not ours to delete
		if(QFileInfo::exists(previous) && !Move(previous, DatedName(previous), QDeadlineTimer(0), nullptr))
			return false;
		if(!Move(previous_new, previous, QDeadlineTimer(0), nullptr))
			return false;
	}
	else if(QFileInfo::exists(previous_new))
	{
		QFile manifest(QDir(previous_new).filePath(manifest_name));
		if(manifest.exists() && !manifest.open(QIODevice::ReadOnly))
			return false; // held by another program for a moment, and it may say that an update is unfinished
		manifest.close();
		// Left by a crash before the manifest was written, or by an undo that could not remove a folder in use
		if(!manifest.exists())
			RemoveManifest(previous_new);
		RemoveIfNoFiles(previous_new);
		if(QFileInfo::exists(previous_new) && !Move(previous_new, DatedName(previous), QDeadlineTimer(0), nullptr))
			return false;
	}
	return true;
}

void PrepareStartCheck(QProcess *process, const QString &exe)
{
	process->setProgram(exe);
	process->setArguments({ QStringLiteral("--check-start") });
	process->setWorkingDirectory(QFileInfo(exe).absolutePath());
	QProcessEnvironment env = RestartEnvironment();
#ifdef Q_OS_WIN
	// A DLL that is missing in the package must not be found in some other program's folder
	const QString windows = env.value(QStringLiteral("SystemRoot"), QStringLiteral("C:\\Windows"));
	env.insert(QStringLiteral("PATH"), windows + QStringLiteral("\\System32;") + windows);
#endif
	process->setProcessEnvironment(env);
}

bool StartCheckPassed(QProcess *process, const QString &release_tag)
{
	QString version = release_tag.trimmed();
	if(version.startsWith(QLatin1Char('v'), Qt::CaseInsensitive))
		version = version.mid(1);
	const QString reported = QString::fromUtf8(process->readAllStandardOutput()).trimmed();
	return process->exitStatus() == QProcess::NormalExit && process->exitCode() == 0 && !version.isEmpty() && reported == version;
}

#ifdef Q_OS_WIN
namespace
{
// Child processes inherit the error mode
class NoDllDialog
{
	public:
		NoDllDialog() : before(GetErrorMode()) { SetErrorMode(before | SEM_FAILCRITICALERRORS); }
		~NoDllDialog() { SetErrorMode(before); }
	private:
		UINT before;
};
}
#endif

void StartWithoutDllDialog(QProcess *process)
{
#ifdef Q_OS_WIN
	NoDllDialog no_dialog;
#endif
	process->start(QIODevice::ReadOnly);
}

UpdateTrial::UpdateTrial(const QString &started_file, QObject *parent)
	: QObject(parent)
	, started_file(started_file)
	, timer(new QTimer(this))
{
	timer->setInterval(200);
	connect(timer, &QTimer::timeout, this, &UpdateTrial::Poll);
}

UpdateTrial::~UpdateTrial()
{
#ifdef Q_OS_WIN
	if(handle)
		CloseHandle(handle);
#endif
}

bool UpdateTrial::Start(QProcess *process, int timeout_ms)
{
#ifdef Q_OS_WIN
	QFile::remove(started_file);
	{
		NoDllDialog no_dialog;
		if(!process->startDetached(&pid))
			return false;
	}
	// If it is gone already there is no process to open, and Poll() sees that it ended
	handle = OpenProcess(SYNCHRONIZE | PROCESS_TERMINATE, FALSE, DWORD(pid));
	deadline = QDeadlineTimer(timeout_ms);
	timer->start();
	return true;
#else
	Q_UNUSED(process);
	Q_UNUSED(timeout_ms);
	return false;
#endif
}

void UpdateTrial::Poll()
{
#ifdef Q_OS_WIN
	const bool ended = !handle || WaitForSingleObject(handle, 0) == WAIT_OBJECT_0; // before the file: it may write that last
	if(QFileInfo::exists(started_file))
	{
		timer->stop();
		emit finished(true);
		return;
	}
	if(!ended && !deadline.hasExpired())
		return;
	timer->stop();
	if(!ended)
	{
		qCWarning(chiakiGui) << "[updater] the new version did not report in time, stopping process" << pid;
		TerminateProcess(handle, 1);
		WaitForSingleObject(handle, 5000);
	}
	emit finished(false);
#endif
}

#ifdef Q_OS_WIN
void UpdateInstalledVersion(const QString &entry_key, const QString &install_dir, const QString &version)
{
	// Not QSettings: it creates the key if there is none, and then an unzipped copy would have an empty entry
	auto read = [&entry_key](const wchar_t *name) {
		wchar_t text[1024];
		DWORD size = sizeof(text);
		const bool ok = RegGetValueW(HKEY_CURRENT_USER, entry_key.toStdWString().c_str(), name, RRF_RT_REG_SZ, nullptr, text, &size) == ERROR_SUCCESS;
		return ok ? QString::fromWCharArray(text) : QString();
	};
	const QString location = read(L"InstallLocation");
	if(location.isEmpty() || QDir::cleanPath(QDir::fromNativeSeparators(location)).compare(QDir::cleanPath(install_dir), Qt::CaseInsensitive) != 0
		|| read(L"DisplayVersion") == version)
		return;
	const std::wstring text = version.toStdWString();
	const LSTATUS result = RegSetKeyValueW(HKEY_CURRENT_USER, entry_key.toStdWString().c_str(), L"DisplayVersion", REG_SZ, text.c_str(),
		DWORD((text.size() + 1) * sizeof(wchar_t)));
	if(result != ERROR_SUCCESS)
		qCWarning(chiakiGui) << "[updater] could not show the version in Installed apps, error" << result;
}

QString AppExePath()
{
	std::wstring exe(32768, L'\0');
	exe.resize(GetModuleFileNameW(nullptr, exe.data(), DWORD(exe.size())));
	return QDir::fromNativeSeparators(QString::fromStdWString(exe));
}
#endif

bool RecoverInterruptedUpdate(int argc, char *argv[])
{
#ifdef Q_OS_WIN
	// Before QApplication: it loads Qt's plugins, and the files may be of two versions
	const QString exe_path = AppExePath();
	UpdateFolder folder(QFileInfo(exe_path).absolutePath());
	if(!folder.SwapUnfinished())
		return false;
	QString why;
	const UpdateFolder::Recovery result = folder.Recover(QStringLiteral(CHIAKI_VERSION), &why);
	if(result == UpdateFolder::Recovery::Busy)
		return true; // the files are being replaced right now
	if(result == UpdateFolder::Recovery::NotNeeded)
		return false;
	QCoreApplication app(argc, argv);
	if(result == UpdateFolder::Recovery::Failed)
	{
		fprintf(stderr, "[updater] could not undo an interrupted update: %s\n", qPrintable(why));
		qputenv(UPDATE_NOTICE_ENV, Tr("An update was interrupted and could not be undone. Run the latest Chiaki-Zero-Setup.exe, or unzip the latest zip over the folder of a portable copy.").toUtf8());
		return false;
	}
	// This process has loaded files of both versions
	folder.ClearStaging();
	folder.Unlock();
	QProcess process;
	process.setProgram(exe_path);
	process.setArguments(QCoreApplication::arguments().mid(1));
	QProcessEnvironment env = RestartEnvironment();
	env.insert(QLatin1String(UPDATE_NOTICE_ENV), Tr("An update was interrupted, so you still have the version from before. Check for updates to try again."));
	process.setProcessEnvironment(env);
	return process.startDetached();
#else
	Q_UNUSED(argc);
	Q_UNUSED(argv);
	return false;
#endif
}

void ReportUpdateStarted()
{
	if(trial_report.isEmpty())
		return;
	QFile started(trial_report);
	if(started.open(QIODevice::WriteOnly))
		trial_report.clear();
	else
		qCWarning(chiakiGui) << "[updater] could not report the start to the old version";
}

#ifdef Q_OS_WIN
namespace
{
// Whether the window has ever been on screen. isExposed() is false again when the app quits.
class ExposeWatch : public QObject
{
	public:
		explicit ExposeWatch(QWindow *window) : QObject(window), seen(window->isExposed()) { window->installEventFilter(this); }
		bool Seen() const { return seen; }
	protected:
		bool eventFilter(QObject *watched, QEvent *event) override
		{
			seen = seen || (event->type() == QEvent::Expose && static_cast<QWindow *>(watched)->isExposed());
			return false;
		}
	private:
		bool seen;
};
}
#endif

QStringList UpdateRestartArguments(const QStringList &arguments)
{
	// As main() reads them: options first, then the command with what belongs to it
	QStringList profile;
	for(int i = 0; i < arguments.size(); i++)
	{
		const QString &a = arguments[i];
		if(!a.startsWith(QLatin1Char('-')))
			return a == QLatin1String("stream") ? profile : arguments;
		if(a.startsWith(QLatin1String("--profile=")))
			profile = QStringList { a };
		if(a == QLatin1String("--profile") || a == QLatin1String("--registkey") || a == QLatin1String("--morning")
			|| a == QLatin1String("--passcode"))
		{
			i++; // the value
			if(a == QLatin1String("--profile"))
				profile = arguments.mid(i - 1, 2);
		}
	}
	return arguments;
}

bool TakeUpdateTrial()
{
	const bool trial = qEnvironmentVariableIsSet(UPDATE_TRIAL_ENV);
	qunsetenv(UPDATE_TRIAL_ENV);
	return trial;
}

void WatchUpdateStart(QWindow *window, bool trial)
{
#ifdef Q_OS_WIN
	const auto folder = std::make_shared<UpdateFolder>(QCoreApplication::applicationDirPath());
	if(trial)
	{
		trial_report = folder->StartedFile();
		// The player may close the window before the timer below has reported
		auto *watch = new ExposeWatch(window);
		QObject::connect(qApp, &QCoreApplication::aboutToQuit, watch, [watch]() {
			if(watch->Seen())
				ReportUpdateStarted();
		});
	}
	const QDir install(QCoreApplication::applicationDirPath());
	// Not before the old version has given up its way back. Also at a normal start, for a player who copied the previous
	// version back.
	auto show_version = [install]() { UpdateInstalledVersion(uninstall_entry, install.path(), QStringLiteral(CHIAKI_VERSION)); };
	if(!trial)
		show_version();
	if(!trial && !install.exists(previous_new_name) && !install.exists(staging_name))
		return;
	auto *timer = new QTimer(window);
	timer->setInterval(1000);
	QObject::connect(timer, &QTimer::timeout, window, [window, timer, folder, show_version, seen = 0, tries = 0]() mutable {
		// One interval on screen: by then the first pictures were drawn with the new libraries
		if(!window->isExposed() && seen < 2)
		{
			seen = 0;
			return;
		}
		if(++seen < 2)
			return;
		if(seen == 2)
			ReportUpdateStarted();
		// The old version holds the lock until it ends. After that nobody can go back any more.
		if(folder->Lock())
		{
			const bool done = folder->Finish();
			folder->Unlock();
			show_version();
			if(done)
				timer->stop();
		}
		if(++tries >= 60)
			timer->stop(); // the next start tries again
	});
	timer->start();
#else
	Q_UNUSED(window);
	Q_UNUSED(trial);
#endif
}

bool UpdateInstallSelfTest()
{
	bool all = true;
	auto report = [&all](const char *name, bool ok, const QString &details = QString()) {
		all = all && ok;
		CHIAKI_LOGI(NULL, "Update selftest %s: %s %s", name, ok ? "PASS" : "FAIL", ok ? "" : qPrintable(details));
	};

	report("restart keeps the arguments", UpdateRestartArguments({}).isEmpty()
		&& UpdateRestartArguments({ "--profile", "Couch", "--opengl" }) == QStringList({ "--profile", "Couch", "--opengl" }));
	report("restart does not start a stream", UpdateRestartArguments({ "stream", "PS5", "192.0.2.1" }).isEmpty()
		&& UpdateRestartArguments({ "--registkey", "stream", "--morning=x", "--fullscreen", "stream", "--profile", "x" }).isEmpty()
		&& UpdateRestartArguments({ "--profile", "stream", "--passcode", "1234", "stream", "PS5", "192.0.2.1" }) == QStringList({ "--profile", "stream" })
		&& UpdateRestartArguments({ "--profile=Couch", "stream", "PS5", "192.0.2.1" }) == QStringList({ "--profile=Couch" }));
	qputenv(UPDATE_TRIAL_ENV, "1");
	report("trial is noticed once", TakeUpdateTrial() && !TakeUpdateTrial() && !qEnvironmentVariableIsSet(UPDATE_TRIAL_ENV));

	// Which file of a release is taken
	{
		const QString hash = QString::fromLatin1(QCryptographicHash::hash("package", QCryptographicHash::Sha256).toHex());
		const QJsonObject zip {
			{ "name", "Chiaki-Zero-Windows-x64.zip" }, { "state", "uploaded" }, { "size", 7 },
			{ "browser_download_url", "https://github.com/o/r/releases/download/v9/Chiaki-Zero-Windows-x64.zip" },
			{ "digest", QString(QStringLiteral("sha256:") + hash) },
		};
		QJsonObject exe = zip;
		exe["name"] = "chiaki.exe";
		UpdateAsset asset;
		QString why;
		auto select = [&](const QJsonArray &assets) {
			why.clear();
			return SelectUpdateAsset(QJsonObject { { "assets", assets } }, &asset, &why);
		};
		auto refuses = [&](const char *key, const QJsonValue &value) {
			QJsonObject bad = zip;
			bad[QLatin1String(key)] = value;
			return !select({ exe, bad }) && !asset.isValid() && !why.isEmpty();
		};
		report("package chosen over exe", select({ exe, zip }) && asset.name == QLatin1String("Chiaki-Zero-Windows-x64.zip")
			&& asset.sha256 == hash.toLatin1() && asset.size == 7);
		report("only the exe is refused", !select({ exe }) && !why.isEmpty());
		report("no checksum is refused", refuses("digest", QJsonValue()) && refuses("digest", "sha256:12") && refuses("digest", QString("md5:" + hash)));
		report("other host is refused", refuses("browser_download_url", "https://example.com/Chiaki-Zero-Windows-x64.zip")
			&& refuses("browser_download_url", "http://github.com/a.zip"));
		report("odd size is refused", refuses("size", 0) && refuses("size", double(max_download_bytes + 1)));
		report("unfinished upload is refused", refuses("state", "starter"));

		select({ zip });
		auto sha = [](const char *data) { return QCryptographicHash::hash(data, QCryptographicHash::Sha256).toHex(); };
		report("download is compared with the checksum", DownloadMatches(asset, 7, sha("package"))
			&& !DownloadMatches(asset, 7, sha("packagf")) && !DownloadMatches(asset, 6, sha("package")));
	}

	QTemporaryDir temp;
	if(!temp.isValid())
		return false;
	int folders = 0;
	auto write = [](const QString &path, const QByteArray &content) {
		QDir().mkpath(QFileInfo(path).absolutePath());
		QFile f(path);
		return f.open(QIODevice::WriteOnly) && f.write(content) == content.size();
	};
	using Tree = QMap<QString, QByteArray>;
	auto fill = [&](const Tree &files) {
		const QDir dir(temp.filePath(QStringLiteral("%1 \u00e6\u65e5").arg(folders++)));
		for(auto it = files.begin(); it != files.end(); it++)
			write(dir.filePath(it.key()), it.value());
		return dir.path();
	};
	// Files and folders, without the updater's own
	auto tree = [](const QString &path) {
		Tree t;
		const QDir dir(path);
		QDirIterator it(path, QDir::AllEntries | QDir::Hidden | QDir::NoDotAndDotDot, QDirIterator::Subdirectories);
		while(it.hasNext())
		{
			it.next();
			const QString rel = dir.relativeFilePath(it.filePath());
			if(rel.startsWith(staging_name) || rel.startsWith(previous_new_name) || rel == QLatin1String(".update.lock"))
				continue;
			QFile f(it.filePath());
			t.insert(rel, it.fileInfo().isDir() ? QByteArray("<folder>") : f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray("<unreadable>"));
		}
		return t;
	};
	auto package = [&](const QByteArray &version, const Tree &extra = {}) {
		Tree files { { "chiaki.exe", "exe " + version }, { "Qt6Core.dll", "core " + version }, { "Qt6Gui.dll", "gui " + version },
			{ "platforms/qwindows.dll", "platform " + version }, { "qml/A/a.qml", "a " + version } };
		files.insert("package-files.txt", "chiaki.exe\r\nQt6Core.dll\r\n");
		files.insert(extra);
		return files;
	};
	const Tree own { { "Player.exe", "exe 1" }, { "notes/mine.txt", "mine" }, { "qml/A/mine.qml", "mine too" } };
	auto install = [&]() {
		Tree files = package("1");
		files.remove("chiaki.exe"); // the player renamed it
		files.insert(own);
		// Two files that no later version has
		files.insert({ { "package-files.txt", "../victim.txt\nQt6Core.dll\nchiaki.exe\nold.dll\nold/o.qml\nPACKAGE-files.txt" },
			{ "old.dll", "old 1" }, { "old/o.qml", "o 1" } });
		return fill(files);
	};
	auto has = [&tree](const QString &dir, const Tree &files) {
		const Tree t = tree(dir);
		for(auto it = files.begin(); it != files.end(); it++)
		{
			if(t.value(it.key()) != it.value())
				return false;
		}
		return true;
	};
	const QString exe = QStringLiteral("Player.exe");
	// Without these of one version there is no start that could undo anything
	const Tree old_start_files { { "Player.exe", "exe 1" }, { "Qt6Core.dll", "core 1" }, { "Qt6Gui.dll", "gui 1" } };
	// What README tells the player to do then
	auto copy_back = [&](const QString &dir) {
		const QDir from(dir + "/previous-version.new");
		QDirIterator it(from.path(), QDir::Files | QDir::Hidden, QDirIterator::Subdirectories);
		while(it.hasNext())
		{
			const QString rel = from.relativeFilePath(it.next());
			QFile f(it.filePath());
			if(rel != manifest_name && f.open(QIODevice::ReadOnly))
				write(QDir(dir).filePath(rel), f.readAll());
		}
	};
	QString why;
	// The package lies where the updater unpacks it
	auto swap = [&](const QString &dir, const Tree &files, const char *old_version) {
		UpdateFolder folder(dir);
		const QString unpacked = folder.StagingDir() + "/unpacked";
		folder.CreateStaging();
		for(auto it = files.begin(); it != files.end(); it++)
			write(unpacked + "/top/" + it.key(), it.value());
		return folder.Swap(UpdateFolder::FindPackage(unpacked), exe, QLatin1String(old_version), &why);
	};

	{
		const QString dir = install();
		UpdateFolder folder(dir), other(dir);
		report("one updater at a time", folder.Lock() && !other.Lock());
		folder.Unlock();
		report("lock is given back", other.Lock());
		other.Unlock();

		const Tree before = tree(dir);
		report("folder accepts updates", folder.AcceptsUpdates(&why) && tree(dir) == before, why);
		QFile::remove(QDir(dir).filePath("Qt6Core.dll"));
		report("folder without a release is refused", !folder.AcceptsUpdates(&why) && !why.isEmpty());
	}
	{
		const QString good = fill({}), unpacked = temp.filePath("unpacked");
		QDir().mkpath(unpacked + "/top");
		auto found = [&](Tree files, const char *leave_out) {
			QDir(unpacked + "/top").removeRecursively();
			files.remove(QLatin1String(leave_out));
			for(auto it = files.begin(); it != files.end(); it++)
				write(unpacked + "/top/" + it.key(), it.value());
			return !UpdateFolder::FindPackage(unpacked).isEmpty();
		};
		report("complete package is found", found(package("2"), ""));
		report("incomplete package is refused", !found(package("2"), "chiaki.exe") && !found(package("2"), "Qt6Core.dll")
			&& !found(package("2"), "platforms/qwindows.dll") && !found(package("2", { { "previous-version/a", "" } }), ""));
		found(package("2"), "");
		write(unpacked + "/second.txt", "");
		report("package beside other files is refused", UpdateFolder::FindPackage(unpacked).isEmpty());
	}
	{
		const QString dir = install();
		const Tree v1 = tree(dir);
		UpdateFolder folder(dir);
		const bool swapped = swap(dir, package("2", { { "qml/B/b.qml", "b 2" } }), "1");
		report("update replaces every file", swapped && has(dir, { { "Player.exe", "exe 2" }, { "Qt6Core.dll", "core 2" },
			{ "platforms/qwindows.dll", "platform 2" }, { "qml/A/a.qml", "a 2" }, { "qml/B/b.qml", "b 2" } })
			&& !tree(dir).contains("chiaki.exe"), why);
		QString no_package;
		report("missing package changes nothing", !UpdateFolder(dir).Swap(QString(), exe, "2", &no_package) && !no_package.isEmpty()
			&& has(dir, { { "Player.exe", "exe 2" } }));
		report("update leaves other files alone", has(dir, { { "notes/mine.txt", "mine" }, { "qml/A/mine.qml", "mine too" } }));
		report("files the new version does not have go with the old one", !tree(dir).contains("old.dll") && !tree(dir).contains("old")
			&& QFileInfo::exists(dir + "/previous-version.new/old.dll") && QFileInfo::exists(dir + "/previous-version.new/old/o.qml"));
		report("update can be undone", folder.Undo(&why) && tree(dir) == v1 && !QFileInfo::exists(dir + "/previous-version.new"), why);

		const bool again = swap(dir, package("2"), "1") && folder.Finish();
		const Tree old_files { { "previous-version/Player.exe", "exe 1" }, { "previous-version/Qt6Core.dll", "core 1" },
			{ "previous-version/platforms/qwindows.dll", "platform 1" }, { "previous-version/qml/A/a.qml", "a 1" } };
		report("previous version is kept", again && has(dir, old_files) && !QFileInfo::exists(dir + "/previous-version.new")
			&& !QFileInfo::exists(folder.StagingDir()), why);

		const Tree v2 = tree(dir);
		const bool third = swap(dir, package("3"), "2");
		report("undoing keeps the older previous version", third && has(dir, { { "Player.exe", "exe 3" } }) && has(dir, old_files)
			&& folder.Undo(&why) && tree(dir) == v2, why);
		report("second update in a row", swap(dir, package("3"), "2") && folder.Finish()
			&& has(dir, { { "Player.exe", "exe 3" }, { "previous-version/Player.exe", "exe 2" }, { "notes/mine.txt", "mine" } }), why);

		write(dir + "/previous-version/mine.txt", "mine");
		const bool fourth = swap(dir, package("4"), "3") && folder.Finish();
		const QStringList kept = QDir(dir).entryList({ "previous-version-*" }, QDir::Dirs);
		report("files the player put in previous-version are kept", fourth && kept.size() == 1
			&& has(dir, { { kept.value(0) + "/mine.txt", "mine" }, { "previous-version/Player.exe", "exe 3" } }), why);
	}
	{
		// The power goes after every possible move
		bool ok = true, came_through = false;
		int no_start = 0;
		for(int stop = 0; !came_through && stop < 100; stop++)
		{
			const QString dir = install();
			const Tree before = tree(dir);
			moves_until_cut = stop;
			came_through = swap(dir, package("2", { { "qml/B/b.qml", "b 2" }, { "tls/t.dll", "tls 2" } }), "1");
			moves_until_cut = -1;
			UpdateFolder next_start(dir);
			ok = ok && next_start.SwapUnfinished() == !came_through;
			if(came_through)
				ok = ok && next_start.Recover("1", &why) == UpdateFolder::Recovery::NotNeeded;
			else
			{
				if(!has(dir, old_start_files))
				{
					no_start++;
					copy_back(dir);
				}
				ok = ok && has(dir, old_start_files) && next_start.Recover("1", &why) == UpdateFolder::Recovery::Undone
					&& tree(dir) == before && !next_start.SwapUnfinished();
			}
		}
		report("interrupted update is undone at the next start", ok && came_through, why);
		// Two moves for each of these files, and no cut after the last one. One for old.dll, which the old version may need too.
		report("old version can start until the last few moves", no_start == 2 * old_start_files.size() - 1 + 1, QString::number(no_start));
	}
	{
		// The same while the update is undone because the new version did not start
		bool ok = true, came_through = false;
		for(int stop = 0; !came_through && stop < 100; stop++)
		{
			const QString dir = install();
			ok = ok && swap(dir, package("1"), "0") && UpdateFolder(dir).Finish(); // an older previous-version, which has to stay
			const Tree before = tree(dir);
			ok = ok && swap(dir, package("2", { { "qml/B/b.qml", "b 2" } }), "1");
			UpdateFolder folder(dir);
			moves_until_cut = stop;
			came_through = folder.Undo(&why);
			moves_until_cut = -1;
			if(!came_through)
			{
				ok = ok && folder.SwapUnfinished() && !folder.Finish();
				const bool new_starts = has(dir, { { "Player.exe", "exe 2" }, { "Qt6Core.dll", "core 2" }, { "Qt6Gui.dll", "gui 2" } });
				if(!new_starts && !has(dir, old_start_files))
					copy_back(dir);
				ok = ok && folder.Recover(new_starts ? "2" : "1", &why) == UpdateFolder::Recovery::Undone;
			}
			ok = ok && tree(dir) == before && !folder.SwapUnfinished() && folder.Finish() && tree(dir) == before
				&& !QFileInfo::exists(dir + "/previous-version.new");
		}
		report("interrupted undo is finished at the next start", ok && came_through, why);
	}
	{
		// The player unzipped a release over an undo that stopped halfway
		const QString dir = install();
		swap(dir, package("2"), "1");
		UpdateFolder folder(dir);
		moves_until_cut = 4;
		const bool stopped = !folder.Undo(&why);
		moves_until_cut = -1;
		const Tree v3 = package("3", { { "Player.exe", "exe 3" } });
		for(auto it = v3.begin(); it != v3.end(); it++)
			write(QDir(dir).filePath(it.key()), it.value());
		report("a release unzipped over an interrupted undo stays", stopped && folder.Recover("3", &why) == UpdateFolder::Recovery::NotNeeded
			&& has(dir, v3) && folder.Finish(), why);
	}
	{
		// What a crash or another program can leave in previous-version.new, without a manifest
		auto goes_on = [&](const char *rel, bool keep) {
			const QString dir = install();
			const QString left = dir + "/previous-version.new/" + rel;
			QDir().mkpath(left.endsWith('/') ? left : QFileInfo(left).path());
			if(!left.endsWith('/'))
				write(left, "left");
			const bool ok = UpdateFolder(dir).Finish() && !QFileInfo::exists(dir + "/previous-version.new") && swap(dir, package("2"), "1");
			const QStringList kept = QDir(dir).entryList({ "previous-version-*" }, QDir::Dirs);
			return ok && (keep ? kept.size() == 1 && has(dir, { { kept.first() + "/" + rel, "left" } }) : kept.isEmpty());
		};
		report("leftover empty folders don't block updates", goes_on("qml/A/", false), why);
		report("leftover temporary manifest does not block updates", goes_on("manifest.json.aB3dE6", false), why);
		report("leftover files are kept and don't block updates", goes_on("qml/A/a.qml", true), why);
		report("damaged manifest does not block updates", goes_on("manifest.json", true), why);
	}
	{
		const QString dir = install();
		moves_until_cut = 3;
		swap(dir, package("2"), "1");
		moves_until_cut = -1;
		UpdateFolder folder(dir), other(dir);
		report("another copy at work is left alone", folder.Lock() && other.LockedByOther() && other.Recover("1", &why) == UpdateFolder::Recovery::Busy);
		folder.Unlock();
		// A folder in its place can be neither created nor removed, like a file in a folder without write access
		QDir().mkpath(dir + "/.update.lock/x");
		why.clear();
		report("lock that can't be made is not another copy", !other.LockedByOther() && other.Recover("1", &why) == UpdateFolder::Recovery::Failed
			&& !why.isEmpty());
	}
	{
		const QString file = temp.filePath("report");
		ReportUpdateStarted();
		const bool silent = !QFileInfo::exists(file);
		trial_report = file;
		ReportUpdateStarted();
		const bool told = QFile::remove(file);
		ReportUpdateStarted();
		report("start is reported once, and only to a waiting version", silent && told && !QFileInfo::exists(file));
	}
	{
		// Interrupted, then the player unzipped the new release over it
		const QString dir = install();
		moves_until_cut = 3;
		swap(dir, package("2"), "1");
		moves_until_cut = -1;
		const Tree v2 = package("2");
		for(auto it = v2.begin(); it != v2.end(); it++)
			write(QDir(dir).filePath(it.key()), it.value());
		UpdateFolder folder(dir);
		report("a release unzipped over it is not undone", folder.Recover("2", &why) == UpdateFolder::Recovery::NotNeeded
			&& has(dir, v2) && folder.Finish(), why);
	}
	{
		const QString dir = install();
		write(dir + "/previous-version.new/manifest.json", R"({"state":"moving","version":"1","replaced":["../victim.txt"],"added":["../victim.txt"]})");
		write(dir + "/../victim.txt", "victim");
		UpdateFolder folder(dir);
		report("manifest can't lead out of the folder", folder.Recover("1", &why) == UpdateFolder::Recovery::NotNeeded
			&& QFileInfo::exists(dir + "/../victim.txt"));
	}
#ifdef Q_OS_WIN
	{
		const QString software = QStringLiteral("HKEY_CURRENT_USER\\Software"), group = QStringLiteral("ChiakiEntryTest%1").arg(QCoreApplication::applicationPid());
		const QString entry = software + QLatin1Char('\\') + group, key = QStringLiteral("Software\\") + group;
		const QString dir = QDir::toNativeSeparators(temp.path());
		auto shown = [&](const QString &location) {
			QSettings(entry, QSettings::NativeFormat).setValue(QStringLiteral("InstallLocation"), location);
			QSettings(entry, QSettings::NativeFormat).setValue(QStringLiteral("DisplayVersion"), QStringLiteral("1"));
			UpdateInstalledVersion(key, temp.path(), QStringLiteral("2"));
			return QSettings(entry, QSettings::NativeFormat).value(QStringLiteral("DisplayVersion")).toString();
		};
		UpdateInstalledVersion(key, temp.path(), QStringLiteral("2"));
		report("unzipped copy gets no entry in Installed apps", !QSettings(software, QSettings::NativeFormat).childGroups().contains(group));
		report("Installed apps shows the new version", shown(dir + QLatin1Char('\\')) == QLatin1String("2") && shown(dir.toUpper()) == QLatin1String("2"));
		report("entry of another folder is left alone", shown(dir + QStringLiteral(" 2\\")) == QLatin1String("1") && shown(QString()) == QLatin1String("1"));
		QSettings(software, QSettings::NativeFormat).remove(group);
	}
	{
		const QString dir = install();
		const Tree before = tree(dir);
		const QString next = fill(package("2"));
		HANDLE held = CreateFileW(NativePath(dir + "/qml/A/a.qml").c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
		UpdateFolder folder(dir);
		const bool swapped = folder.Swap(next, exe, "1", &why);
		const bool same = tree(dir) == before;
		CloseHandle(held);
		report("file in use: nothing changes", held != INVALID_HANDLE_VALUE && !swapped && same && why.contains("a.qml")
			&& !QFileInfo::exists(dir + "/previous-version.new"), why);
	}
	{
		const QString dir = install();
		const Tree before = tree(dir);
		swap(dir, package("2"), "1");
		UpdateFolder folder(dir);
		HANDLE held = CreateFileW(NativePath(dir + "/Qt6Gui.dll").c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
		const bool failed = !folder.Undo(&why) && why.contains("Qt6Gui.dll") && folder.SwapUnfinished() && !folder.Finish();
		CloseHandle(held);
		report("undo with a file in use is done again", held != INVALID_HANDLE_VALUE && failed
			&& folder.Recover("1", &why) == UpdateFolder::Recovery::Undone && tree(dir) == before, why);
	}
	{
		// Explorer looks into a folder that the undo wants to remove
		const QString dir = install();
		swap(dir, package("2"), "1");
		UpdateFolder folder(dir);
		HANDLE held = CreateFileW(NativePath(dir + "/previous-version.new/qml/A").c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE,
			nullptr, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, nullptr);
		const bool undone = folder.Undo(&why) && has(dir, old_start_files);
		const bool waits = !folder.Finish();
		CloseHandle(held);
		report("folder in use blocks updates only while it is", held != INVALID_HANDLE_VALUE && undone && waits && folder.Finish()
			&& swap(dir, package("2"), "1"), why);
	}
	{
		// A running app has its DLLs loaded; those can be moved, but not overwritten or deleted
		const QString dir = install(), dll = dir + "/Qt6Core.dll";
		QFile::remove(dll);
		const bool copied = QFile::copy(qEnvironmentVariable("SystemRoot") + "/System32/version.dll", dll);
		const Tree before = tree(dir);
		const HMODULE loaded = LoadLibraryW(NativePath(dll).c_str());
		UpdateFolder folder(dir);
		const bool swapped = swap(dir, package("2"), "1") && has(dir, { { "Qt6Core.dll", "core 2" } });
		report("loaded DLL is replaced and put back", copied && loaded && swapped && folder.Undo(&why) && tree(dir) == before, why);
		if(loaded)
			FreeLibrary(loaded);
	}
	{
		// The app alone, without its DLLs, as in an incomplete package
		const QString lone = temp.filePath("lone/chiaki.exe");
		QDir().mkpath(QFileInfo(lone).path());
		QFile::copy(QCoreApplication::applicationFilePath(), lone);
		QProcess process;
		PrepareStartCheck(&process, lone);
		StartWithoutDllDialog(&process);
		const bool ended = process.waitForFinished(20000);
		report("package without DLLs fails the start check", ended && !StartCheckPassed(&process, QStringLiteral(CHIAKI_VERSION)),
			ended ? QString() : QStringLiteral("a dialog waits"));
	}
	{
		const QString started = temp.filePath("started");
		auto trial = [&](const QString &command, int timeout_ms, bool *ok) {
			QProcess process;
			process.setProgram(qEnvironmentVariable("ComSpec"));
			process.setNativeArguments(QStringLiteral("/c ") + command);
			process.setCreateProcessArgumentsModifier([](QProcess::CreateProcessArguments *args) {
				args->flags = (args->flags & ~DWORD(CREATE_NEW_CONSOLE)) | CREATE_NO_WINDOW;
			});
			UpdateTrial t(started);
			QEventLoop loop;
			QObject::connect(&t, &UpdateTrial::finished, &loop, [&](bool result) { *ok = result; loop.quit(); });
			if(!t.Start(&process, timeout_ms))
				return qint64(-1);
			QTimer::singleShot(15000, &loop, &QEventLoop::quit);
			loop.exec();
			return t.Pid();
		};
		auto running = [](qint64 pid) {
			HANDLE h = OpenProcess(SYNCHRONIZE, FALSE, DWORD(pid));
			const bool alive = h && WaitForSingleObject(h, 0) == WAIT_TIMEOUT;
			if(h)
				CloseHandle(h);
			return alive;
		};
		bool ok = false;
		write(started, "from an earlier try");
		report("new version that reports", trial(QStringLiteral("echo.>\"%1\"").arg(QDir::toNativeSeparators(started)), 10000, &ok) > 0 && ok);
		ok = true;
		QElapsedTimer took;
		took.start();
		report("new version that exits early", trial("exit 3", 10000, &ok) > 0 && !ok && took.elapsed() < 8000);
		ok = true;
		const qint64 pid = trial("ping -n 6 127.0.0.1 >nul", 1000, &ok);
		report("new version that hangs is stopped", pid > 0 && !ok && !running(pid));
	}
#endif
	fflush(stdout);
	return all;
}
