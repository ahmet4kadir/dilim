// All user-visible text, English and Turkish side by side. A missing
// translation is a compile error.
#pragma once
#include "common.h"

namespace dilim {

// clang-format off
#define DILIM_STRINGS(X) \
  /* navigation */ \
  X(NavOverview, L"Overview", L"Genel bakış") \
  X(NavExplore, L"Explore", L"Gezgin") \
  X(NavFiles, L"Files", L"Dosyalar") \
  X(NavTypes, L"File types", L"Dosya türleri") \
  X(NavCleanup, L"Cleanup", L"Temizlik") \
  X(NavHistory, L"History", L"Geçmiş") \
  X(NavMemory, L"Memory", L"Bellek") \
  X(NavDrivers, L"Drivers", L"Sürücüler") \
  X(NavHealth, L"Disk health", L"Disk sağlığı") \
  X(NavStartup, L"Startup", L"Başlangıç") \
  X(NavSettings, L"Settings", L"Ayarlar") \
  /* overview */ \
  X(ScanSelected, L"Scan selected", L"Seçilenleri tara") \
  X(ScanFolder, L"Scan a folder\x2026", L"Klasör tara\x2026") \
  X(Cancel, L"Cancel", L"İptal") \
  X(OverviewHint, L"Pick the disks to look at. They are scanned at the same time.", L"Bakmak istediğin diskleri seç. Hepsi aynı anda taranır.") \
  X(FreeOf, L"{0} free of {1}", L"{1} alanın {0} boş") \
  X(UsedPercent, L"{0} used", L"{0} dolu") \
  X(Scanning, L"Scanning\x2026 {0} files, {1}", L"Taranıyor\x2026 {0} dosya, {1}") \
  X(Finishing, L"Finishing\x2026", L"Tamamlanıyor\x2026") \
  X(ScannedAt, L"{0} files \x00B7 scanned {1} in {2} s \x00B7 {3}", L"{0} dosya \x00B7 {1}, {2} sn \x00B7 {3}") \
  X(NotScanned, L"Not scanned yet", L"Henüz taranmadı") \
  X(ModeMft, L"NTFS file table", L"NTFS dosya tablosu") \
  X(ModeFolders, L"folder listing", L"klasör listesi") \
  X(DeniedFolders, L"{0} folders could not be read without administrator rights.", L"Yönetici izni olmadan {0} klasör okunamadı.") \
  X(RestartAdmin, L"Restart as administrator", L"Yönetici olarak yeniden başlat") \
  X(AdminHint, L"Administrator mode reads the NTFS file table directly: much faster, and nothing is hidden.", L"Yönetici modunda NTFS dosya tablosu doğrudan okunur: çok daha hızlıdır ve hiçbir şey gizli kalmaz.") \
  X(WhatFills, L"What fills your disks", L"Disklerini ne dolduruyor") \
  X(CouldFree, L"Could be freed", L"Açılabilecek yer") \
  X(CouldFreeEasy, L"from safe and low-risk suggestions", L"güvenli ve düşük riskli önerilerden") \
  X(CouldFreeRest, L"and {0} more that you should look through yourself", L"ayrıca kendin bakıp karar vermen gereken {0}") \
  X(SeeSuggestions, L"See suggestions", L"Önerilere bak") \
  X(Analyzing, L"Looking for things to clean up\x2026", L"Temizlenebilecekler aranıyor\x2026") \
  /* categories */ \
  X(CatOther, L"Other", L"Diğer") \
  X(CatApps, L"Apps and game data", L"Program ve oyun verisi") \
  X(CatVideo, L"Video", L"Video") \
  X(CatImages, L"Images", L"Resim") \
  X(CatArchives, L"Archives", L"Arşiv") \
  X(CatAudio, L"Audio", L"Ses") \
  X(CatDocuments, L"Documents", L"Belge") \
  X(CatCode, L"Code and data", L"Kod ve veri") \
  X(CatDiskImages, L"Disk images", L"Disk kalıbı") \
  /* explore */ \
  X(ColName, L"Name", L"Ad") \
  X(ColSize, L"On disk", L"Diskte") \
  X(ColLogical, L"File size", L"Dosya boyutu") \
  X(ColShare, L"Share", L"Pay") \
  X(ColFiles, L"Files", L"Dosya") \
  X(ColModified, L"Modified", L"Değiştirilme") \
  X(ColAccessed, L"Last access", L"Son erişim") \
  X(ColFolder, L"Folder", L"Klasör") \
  X(ColType, L"Type", L"Tür") \
  X(ScanFirst, L"Scan a disk first to see it here.", L"Burada görmek için önce bir disk tara.") \
  X(AllDisks, L"All disks", L"Tüm diskler") \
  X(RestItems, L"Smaller items in {0}", L"{0} içindeki küçük öğeler") \
  X(MenuOpen, L"Show in Explorer", L"Explorer'da göster") \
  X(MenuCopyPath, L"Copy path", L"Yolu kopyala") \
  X(MenuCopyDetails, L"Copy details", L"Ayrıntıları kopyala") \
  X(MenuZoom, L"Zoom in here", L"Buraya yakınlaş") \
  X(MenuRecycle, L"Move to Recycle Bin\x2026", L"Geri Dönüşüm Kutusu'na taşı\x2026") \
  X(FlagLink, L"link, not counted", L"bağlantı, sayılmadı") \
  X(FlagCloud, L"cloud only", L"yalnızca bulutta") \
  X(FlagHardLink, L"hard link, counted once", L"sabit bağlantı, bir kez sayıldı") \
  X(FlagDenied, L"no permission", L"izin yok") \
  /* files */ \
  X(SearchHint, L"Search by name, e.g. backup or *.mp4", L"Ada göre ara, ör. yedek ya da *.mp4") \
  X(AnyType, L"Any type", L"Tüm türler") \
  X(AnySize, L"Any size", L"Tüm boyutlar") \
  X(AnyAge, L"Any date", L"Tüm tarihler") \
  X(OlderThan, L"Unchanged for {0}", L"{0} değişmedi") \
  X(Months6, L"6 months", L"6 aydır") \
  X(Year1, L"1 year", L"1 yıldır") \
  X(Years2, L"2 years", L"2 yıldır") \
  X(MatchSummary, L"{0} files, {1} on disk", L"{0} dosya, diskte {1}") \
  X(ShowingTop, L"the list shows the largest {0}", L"listede en büyük {0} tanesi var") \
  X(FilesAsFolders, L"Folders", L"Klasörler") \
  X(FilesAsList, L"List", L"Liste") \
  X(NoMatches, L"Nothing matches these filters.", L"Bu filtrelere uyan bir şey yok.") \
  /* types */ \
  X(ByCategory, L"By category", L"Kategoriye göre") \
  X(ByExtension, L"By extension", L"Uzantıya göre") \
  X(NoExtension, L"(no extension)", L"(uzantısız)") \
  /* cleanup */ \
  X(GroupTemp, L"Temporary files", L"Geçici dosyalar") \
  X(GroupCache, L"Caches", L"Önbellekler") \
  X(GroupDownloads, L"Old downloads", L"Eski indirmeler") \
  X(GroupDuplicates, L"Duplicate files", L"Kopya dosyalar") \
  X(GroupDeveloper, L"Developer leftovers", L"Geliştirici artıkları") \
  X(GroupUnused, L"Unused large files", L"Kullanılmayan dosyalar") \
  X(GroupGames, L"Unused games and apps", L"Kullanılmayan oyun/program") \
  X(GroupWindows, L"Windows leftovers", L"Windows kalıntıları") \
  X(GroupAi, L"Suggested by AI", L"Yapay zekânın önerileri") \
  X(GroupBin, L"Recycle Bin", L"Geri Dönüşüm Kutusu") \
  X(RiskSafe, L"Safe", L"Güvenli") \
  X(RiskLow, L"Low risk", L"Düşük risk") \
  X(RiskMedium, L"Check first", L"Önce kontrol et") \
  X(RiskHigh, L"Be careful", L"Dikkatli ol") \
  X(ConfHigh, L"High confidence", L"Eminlik: yüksek") \
  X(ConfMedium, L"Medium confidence", L"Eminlik: orta") \
  X(ConfLow, L"Low confidence", L"Eminlik: düşük") \
  X(LastUsed, L"Last used about {0}", L"Son kullanım yaklaşık {0}") \
  X(LastUsedUnknown, L"Last use unknown", L"Son kullanım bilinmiyor") \
  X(NothingSelected, L"Nothing is selected. Nothing is ever deleted without your confirmation.", L"Hiçbir şey seçili değil. Onayın olmadan hiçbir şey silinmez.") \
  X(SelectedSummary, L"{0} selected \x00B7 {1}", L"{0} öneri seçili \x00B7 {1}") \
  X(ReviewAndClean, L"Review and clean\x2026", L"Gözden geçir ve temizle\x2026") \
  X(FindDuplicates, L"Find duplicates", L"Kopyaları bul") \
  X(DuplicatesHint, L"Finding duplicates reads file contents, so it only runs when you ask. Cloud-only files are skipped.", L"Kopya aramak dosya içeriklerini okur; bu yüzden yalnızca sen isteyince çalışır. Yalnızca bulutta duran dosyalar atlanır.") \
  X(DuplicatesProgress, L"Comparing files\x2026 {0} read", L"Dosyalar karşılaştırılıyor\x2026 {0} okundu") \
  X(NoSuggestions, L"Nothing to suggest here.", L"Burada önerilecek bir şey yok.") \
  X(ActionUninstallSteam, L"Uninstall in Steam", L"Steam'den kaldır") \
  X(ActionOpenApps, L"Open Installed apps", L"Yüklü uygulamaları aç") \
  X(ActionEmptyBin, L"Empty\x2026", L"Boşalt\x2026") \
  X(ActionCopyCommand, L"Copy command", L"Komutu kopyala") \
  X(SeveralPlaces, L"{0} places", L"{0} konum") \
  /* reasons */ \
  X(ReasonTemp, L"Items in your temp folder that nothing has changed for over {0} days.", L"Geçici klasöründe {0} günden uzun süredir değişmeyen öğeler.") \
  X(ReasonCache, L"A cache: {0} rebuilds it when needed. Close the app first.", L"Önbellek: {0} gerektiğinde yeniden oluşturur. Önce programı kapat.") \
  X(ReasonPackageCache, L"Downloaded packages of {0}. They are downloaded again when a project needs them.", L"{0} için indirilmiş paketler. Bir proje istediğinde yeniden indirilir.") \
  X(ReasonModelCache, L"Downloaded AI models of {0}. Downloading them again can take long.", L"{0} için indirilmiş yapay zekâ modelleri. Yeniden indirmek uzun sürebilir.") \
  X(ReasonCrashDumps, L"Crash reports of programs. Only useful while investigating a crash.", L"Program çökme kayıtları. Yalnızca bir çökme incelenirken işe yarar.") \
  X(ReasonDownload, L"In Downloads for {0} days without a sign of use.", L"{0} gündür İndirilenler'de, kullanıldığına dair iz yok.") \
  X(ReasonInstaller, L"An installer that has been in Downloads for {0} days. The installed program does not need it.", L"{0} gündür İndirilenler'de duran kurulum dosyası. Kurulu programın buna ihtiyacı yok.") \
  X(ReasonExtracted, L"An archive next to a folder with the same name, so it is probably extracted already.", L"Yanında aynı adlı klasör olan bir arşiv; büyük olasılıkla zaten açılmış.") \
  X(ReasonSmallDownloads, L"{0} smaller items that have been in Downloads for over {1} days.", L"{1} günden uzun süredir İndirilenler'de duran {0} küçük öğe.") \
  X(ReasonDevRestore, L"Can be recreated with \x201C{0}\x201D. Project untouched for {1} days.", L"\x201C{0}\x201D ile yeniden oluşturulur. Projeye {1} gündür dokunulmamış.") \
  X(ReasonDevBuild, L"Build output of a {0} project, recreated by the next build. Project untouched for {1} days.", L"{0} projesinin derleme çıktısı; sonraki derlemede yeniden oluşur. Projeye {1} gündür dokunulmamış.") \
  X(ReasonDocker, L"Disk image of Docker/WSL. Do not delete it. The command removes unused images; the file itself shrinks only after compacting.", L"Docker/WSL disk kalıbı. Silme. Komut kullanılmayan kalıpları temizler; dosyanın kendisi ancak sıkıştırınca küçülür.") \
  X(ReasonUnused, L"No sign of use for {0} days. Unused does not mean unwanted: this may be your only copy.", L"{0} gündür kullanıldığına dair iz yok. Kullanılmıyor olması gereksiz demek değil: tek kopyan olabilir.") \
  X(ReasonGame, L"Not played for {0} days.", L"{0} gündür oynanmamış.") \
  X(ReasonGameNever, L"Installed, but Steam has no record of playing it on this PC.", L"Kurulu, ama Steam'de bu bilgisayarda oynandığına dair kayıt yok.") \
  X(ReasonApp, L"Not started for {0} days.", L"{0} gündür açılmamış.") \
  X(ReasonPortable, L"A folder with its own program, not registered in Windows, with no sign of use for {0} days. Saves or settings may be inside.", L"İçinde kendi programı olan, Windows'a kayıtlı olmayan ve {0} gündür kullanıldığına dair iz bulunmayan klasör. İçinde kayıt ya da ayar dosyaları olabilir.") \
  X(ReasonDuplicate, L"{0} identical copies. The one kept is {1}.", L"{0} birebir kopya. Kalacak olan: {1}.") \
  X(ReasonBin, L"{0} items you already deleted on {1}. Emptying is permanent.", L"{1} üzerinde daha önce sildiğin {0} öğe. Boşaltınca geri alınamaz.") \
  X(ReasonWindowsOld, L"The previous Windows version. Without it you cannot go back to it.", L"Önceki Windows sürümü. Silinirse o sürüme geri dönemezsin.") \
  X(ReasonWindowsSetup, L"Left over from a Windows upgrade.", L"Bir Windows yükseltmesinden kalmış.") \
  X(ReasonWindowsUpdate, L"Downloaded updates. Windows downloads again what it still needs.", L"İndirilmiş güncellemeler. Windows gerekenleri yeniden indirir.") \
  X(ReasonWindowsDump, L"Memory contents saved after a blue screen. Only useful while investigating the crash.", L"Mavi ekrandan sonra kaydedilen bellek içeriği. Yalnızca çökme incelenirken işe yarar.") \
  X(ReasonAi, L"\x201C{0}\x201D", L"\x201C{0}\x201D") \
  X(AiHint, L"An assistant you connected thinks these can go. It only saw names, sizes and dates, never the contents. Check each one yourself.", L"Bağladığın yapay zekâ bunların silinebileceğini düşünüyor. Yalnızca ad, boyut ve tarihleri gördü, içeriği görmedi. Her birine kendin bak.") \
  X(AiClear, L"Clear list", L"Listeyi temizle") \
  X(AiDismiss, L"Remove from this list", L"Bu listeden çıkar") \
  X(NoteWindows, L"Dilim does not touch it. Windows' own Disk Cleanup removes it safely.", L"Dilim buna dokunmaz. Windows'un kendi Disk Temizleme aracı güvenle siler.") \
  X(ActionWindowsCleanup, L"Open Disk Cleanup", L"Disk Temizleme'yi aç") \
  X(NoteCloud, L"In OneDrive: deleting it here also deletes it from the cloud and your other devices.", L"OneDrive içinde: buradan silersen buluttan ve diğer cihazlarından da silinir.") \
  X(NoteWhole, L"Removed through its own uninstaller, not by deleting files.", L"Dosya silerek değil, kendi kaldırma aracıyla kaldırılır.") \
  /* evidence */ \
  X(EvidenceSteam, L"Steam play record", L"Steam oynama kaydı") \
  X(EvidenceProgram, L"Windows program usage record", L"Windows program kullanım kaydı") \
  X(EvidenceRecent, L"Windows recently opened list", L"Windows son açılanlar listesi") \
  X(EvidenceAccess, L"last access date", L"son erişim tarihi") \
  X(EvidenceBulk, L"modified date only; the access dates in this folder were all changed at once, probably by a scan or backup", L"yalnızca değiştirilme tarihi; bu klasördeki erişim tarihleri topluca değişmiş, büyük olasılıkla bir tarama ya da yedekleme yüzünden") \
  X(EvidenceNoTracking, L"modified date only; Windows does not record access dates on this disk", L"yalnızca değiştirilme tarihi; Windows bu diskte erişim tarihi tutmuyor") \
  X(EvidenceProject, L"latest change in the project", L"projedeki son değişiklik") \
  X(BasedOn, L"Based on: {0}", L"Dayanak: {0}") \
  /* confirm */ \
  X(ConfirmTitle, L"Move to Recycle Bin?", L"Geri Dönüşüm Kutusu'na taşınsın mı?") \
  X(ConfirmTitlePermanent, L"Delete permanently?", L"Kalıcı olarak silinsin mi?") \
  X(ConfirmBody, L"{0} items, {1}. The space becomes free once you empty the Recycle Bin.", L"{0} öğe, {1}. Yer, Geri Dönüşüm Kutusu'nu boşaltınca açılır.") \
  X(ConfirmBodyPermanent, L"{0} items, {1}. This cannot be undone.", L"{0} öğe, {1}. Bu işlem geri alınamaz.") \
  X(ConfirmPermanentOption, L"Delete permanently instead of using the Recycle Bin", L"Geri Dönüşüm Kutusu yerine kalıcı olarak sil") \
  X(ConfirmCloud, L"Some items are in OneDrive and will also disappear from the cloud.", L"Bazı öğeler OneDrive'da; buluttan da silinecekler.") \
  X(ConfirmMove, L"Move to Recycle Bin", L"Geri Dönüşüm Kutusu'na taşı") \
  X(ConfirmDelete, L"Delete permanently", L"Kalıcı olarak sil") \
  X(ConfirmBin, L"Empty the Recycle Bin on {0}? {1} items, {2}, will be gone for good.", L"{0} üzerindeki Geri Dönüşüm Kutusu boşaltılsın mı? {1} öğe ({2}) kalıcı olarak silinir.") \
  X(AndMore, L"and {0} more", L"ve {0} öğe daha") \
  X(Deleting, L"Working\x2026", L"İşleniyor\x2026") \
  X(Close, L"Close", L"Kapat") \
  X(ResultTitle, L"Done", L"Bitti") \
  X(ResultMoved, L"{0} items moved to the Recycle Bin ({1}).", L"{0} öğe Geri Dönüşüm Kutusu'na taşındı ({1}).") \
  X(ResultDeleted, L"{0} items deleted ({1}).", L"{0} öğe silindi ({1}).") \
  X(ResultSkipped, L"{0} items were left alone:", L"{0} öğeye dokunulmadı:") \
  X(ResultSimulated, L"Demo mode: nothing was really changed.", L"Demo modu: gerçekte hiçbir şey değişmedi.") \
  /* why something was not deleted */ \
  X(WhyProtected, L"protected system location", L"korunan sistem konumu") \
  X(WhyContainer, L"one of your main folders", L"ana klasörlerinden biri") \
  X(WhyOtherUser, L"belongs to another user", L"başka bir kullanıcıya ait") \
  X(WhyInvalid, L"not a plain local path", L"sıradan bir yerel yol değil") \
  X(WhyChanged, L"changed since the scan", L"taramadan sonra değişmiş") \
  X(WhyMissing, L"no longer there", L"artık yerinde değil") \
  X(WhyLink, L"is or passes through a link", L"bağlantı ya da bağlantının içinden geçiyor") \
  X(WhyNoBin, L"does not fit in the Recycle Bin", L"Geri Dönüşüm Kutusu'na sığmıyor") \
  X(WhyInUse, L"in use or no permission", L"kullanımda ya da izin yok") \
  X(WhyLastCopy, L"no unchanged copy would remain", L"değişmemiş bir kopya kalmazdı") \
  X(WhyInstalled, L"belongs to an installed program; uninstall it instead", L"kurulu bir programa ait; onun yerine programı kaldır") \
  X(WhyExcluded, L"on your list of excluded folders", L"hariç tuttuğun klasörler arasında") \
  X(WhyOneDrive, L"in OneDrive, and moving it would remove it from the cloud", L"OneDrive içinde; taşınırsa buluttan silinirdi") \
  X(WhySteam, L"a Steam game, which Steam moves itself", L"Steam oyunu; bunu Steam kendisi taşır") \
  X(WhyExists, L"something with this name is already at the target", L"hedefte bu adda bir şey zaten var") \
  X(WhyNoSpace, L"not enough free space at the target", L"hedefte yeterli boş yer yok") \
  X(WhyNotNtfs, L"the target disk is not formatted with NTFS", L"hedef disk NTFS biçiminde değil") \
  X(WhyHasLinks, L"contains links to other places", L"içinde başka yerlere bağlantılar var") \
  X(WhyCloud, L"contains files that exist only in the cloud", L"içinde yalnızca bulutta duran dosyalar var") \
  X(WhyCopyFailed, L"the copy failed or was not identical", L"kopyalama başarısız oldu ya da birebir aynı çıkmadı") \
  X(WhyCancelled, L"cancelled", L"iptal edildi") \
  /* moving */ \
  X(MenuMove, L"Move to another disk\x2026", L"Başka diske taşı\x2026") \
  X(MoveSelected, L"Move to another disk\x2026", L"Başka diske taşı\x2026") \
  X(MoveInSteam, L"Move\x2026", L"Taşı\x2026") \
  X(MoveTitle, L"Move to another disk?", L"Başka diske taşınsın mı?") \
  X(MoveBody, L"{0} items, {1}. Each one is copied and compared byte by byte with the original. Only then is the original removed.", L"{0} öğe, {1}. Her biri kopyalanır ve aslıyla bayt bayt karşılaştırılır. Asıl dosya ancak bundan sonra kaldırılır.") \
  X(MoveTarget, L"Target", L"Hedef") \
  X(MoveTargetFree, L"{0} free", L"{0} boş") \
  X(MoveTooLarge, L"Not enough: {0} needed, {1} free", L"Yetmiyor: {0} gerekli, {1} boş") \
  X(MoveOtherFolder, L"Choose a folder\x2026", L"Klasör seç\x2026") \
  X(MoveNoTarget, L"No other NTFS disk was found.", L"Başka bir NTFS disk bulunamadı.") \
  X(MovePermanent, L"Remove the originals right away instead of using the Recycle Bin", L"Asılları Geri Dönüşüm Kutusu yerine hemen kaldır") \
  X(MoveBinHint, L"The originals go to the Recycle Bin, so the space becomes free once you empty it.", L"Asıllar Geri Dönüşüm Kutusu'na gider; yer, kutuyu boşaltınca açılır.") \
  X(MoveBinTooSmall, L"Too large for the Recycle Bin of this disk. Moving works only with the option above.", L"Bu diskin Geri Dönüşüm Kutusu'na sığmaz. Yalnızca yukarıdaki seçenekle taşınabilir.") \
  X(MoveLink, L"Leave a link at the old place, so programs and shortcuts still find the folders", L"Eski yerde bağlantı bırak; programlar ve kısayollar klasörleri bulmaya devam etsin") \
  X(MoveStart, L"Move", L"Taşı") \
  X(MoveCopying, L"Copying\x2026", L"Kopyalanıyor\x2026") \
  X(MoveComparing, L"Comparing with the original\x2026", L"Aslıyla karşılaştırılıyor\x2026") \
  X(MoveFinishing, L"Finishing\x2026", L"Tamamlanıyor\x2026") \
  X(ResultRelocated, L"{0} items moved to the other disk ({1}).", L"{0} öğe diğer diske taşındı ({1}).") \
  X(ResultLeftover, L"Moved, but part of the original is still here. You can delete it.", L"Taşındı, ama aslının bir kısmı hâlâ burada. Silebilirsin.") \
  /* exporting */ \
  X(ExportCsv, L"Save as CSV\x2026", L"CSV olarak kaydet\x2026") \
  X(MenuExportFolders, L"Save folder sizes as CSV\x2026", L"Klasör boyutlarını CSV olarak kaydet\x2026") \
  X(ExportDone, L"{0} rows saved to {1}", L"{0} satır kaydedildi: {1}") \
  X(ExportFailed, L"The file could not be written: {0}", L"Dosya yazılamadı: {0}") \
  X(CsvPath, L"Path", L"Yol") \
  X(CsvOnDisk, L"On disk (bytes)", L"Diskte (bayt)") \
  X(CsvSize, L"File size (bytes)", L"Dosya boyutu (bayt)") \
  /* disk health */ \
  X(HealthHint, L"This is what the disks report about themselves. A disk can also fail without warning, so a good report does not replace a backup.", L"Bunlar disklerin kendi hakkında bildirdikleri. Bir disk uyarı vermeden de bozulabilir; iyi rapor yedeğin yerini tutmaz.") \
  X(HealthLoading, L"Asking the disks\x2026", L"Disklere soruluyor\x2026") \
  X(HealthGood, L"No problems reported", L"Bildirilen sorun yok") \
  X(HealthWatch, L"Works, but make sure you have a backup", L"Çalışıyor, ama yedeğin olduğundan emin ol") \
  X(HealthBad, L"May fail soon. Back up your files now", L"Yakında bozulabilir. Dosyalarını şimdi yedekle") \
  X(HealthUnknown, L"Does not report its condition. This is common with USB adapters.", L"Durumunu bildirmiyor. USB adaptörlerinde sık görülür.") \
  X(HealthFailing, L"The disk itself warns that it is failing.", L"Disk, bozulmakta olduğunu kendisi bildiriyor.") \
  X(HealthUnreadable, L"{0} places could not be read reliably.", L"{0} yer güvenilir biçimde okunamadı.") \
  X(HealthReplaced, L"{0} worn-out places were replaced by spare ones.", L"{0} bozuk yer yedekleriyle değiştirilmiş.") \
  X(HealthDataErrors, L"{0} reads or writes failed so far.", L"Bugüne dek {0} okuma ya da yazma başarısız olmuş.") \
  X(HealthWorn, L"{0}% of the rated lifetime is used up.", L"Öngörülen ömrün %{0} kadarı kullanılmış.") \
  X(HealthHot, L"Running hot at {0} °C.", L"{0} °C ile fazla sıcak çalışıyor.") \
  X(FactTemperature, L"Temperature", L"Sıcaklık") \
  X(FactLife, L"Lifetime used", L"Kullanılan ömür") \
  X(FactHours, L"Powered on", L"Açık kaldığı süre") \
  X(FactWritten, L"Written so far", L"Bugüne dek yazılan") \
  X(FactReplaced, L"Replaced sectors", L"Değiştirilen sektör") \
  X(FactErrors, L"Data errors", L"Veri hatası") \
  X(HoursN, L"{0} hours", L"{0} saat") \
  X(DiskSsd, L"SSD", L"SSD") \
  X(DiskHdd, L"Hard disk", L"Sabit disk") \
  X(Refresh, L"Refresh", L"Yenile") \
  /* startup programs */ \
  X(StartupSummary, L"{0} programs start with Windows, {1} are turned off", L"Windows ile {0} program başlıyor, {1} tanesi kapalı") \
  X(StartupMemory, L"The ones that are on use {0} of memory right now.", L"Açık olanlar şu an {0} bellek kullanıyor.") \
  X(StartupHint, L"Turning one off only stops it from starting by itself. It stays installed, and you can turn it on again here. Keep security, sound and touchpad programs on.", L"Kapatmak yalnızca kendiliğinden başlamasını önler. Program kurulu kalır, buradan yeniden açabilirsin. Güvenlik, ses ve dokunmatik yüzey programlarını açık bırak.") \
  X(StartupLoading, L"Reading the list of startup programs\x2026", L"Başlangıç programları okunuyor\x2026") \
  X(StartupNone, L"Nothing starts with Windows.", L"Windows ile başlayan bir şey yok.") \
  X(StartupFailed, L"{0} could not be changed.", L"{0} değiştirilemedi.") \
  X(StartupNeedsAdmin, L"Set for all users. Restart as administrator to change it.", L"Tüm kullanıcılar için ayarlı. Değiştirmek için yönetici olarak yeniden başlat.") \
  X(StartupPolicy, L"Set by your organization.", L"Kuruluşun tarafından belirlenmiş.") \
  X(StartupMissing, L"program no longer exists", L"program artık yok") \
  X(StartupOpenSettings, L"Windows settings", L"Windows ayarları") \
  X(TurnOff, L"Turn off", L"Kapat") \
  X(TurnOn, L"Turn on", L"Aç") \
  X(ColPublisher, L"Publisher", L"Yayımcı") \
  X(ColState, L"State", L"Durum") \
  X(StateOn, L"On", L"Açık") \
  X(StateOff, L"Off", L"Kapalı") \
  /* exclusions */ \
  X(MenuExclude, L"Never suggest this", L"Bunu bir daha önerme") \
  X(SetExcluded, L"Excluded folders", L"Hariç tutulan klasörler") \
  X(ExcludedHint, L"Still counted in sizes, but never suggested, deleted or moved.", L"Boyutlarda sayılır, ama önerilmez, silinmez ve taşınmaz.") \
  X(ExcludedNone, L"None. Right-click a suggestion or a folder to add it.", L"Yok. Eklemek için bir öneriye ya da klasöre sağ tıkla.") \
  X(AddFolder, L"Add a folder\x2026", L"Klasör ekle\x2026") \
  X(Remove, L"Remove", L"Kaldır") \
  /* history */ \
  X(HistoryHint, L"Every scan is remembered, on this PC only. Compare two of them to see what grew.", L"Her tarama yalnızca bu bilgisayarda saklanır. İkisini karşılaştırıp neyin büyüdüğünü gör.") \
  X(HistoryNeedTwo, L"Scan this disk at least twice to see what changed.", L"Neyin değiştiğini görmek için bu diski en az iki kez tara.") \
  X(CompareWith, L"Compared with {0}", L"{0} ile karşılaştırma") \
  X(ColChange, L"Change", L"Değişim") \
  X(ColBefore, L"Before", L"Önce") \
  X(ColNow, L"Now", L"Şimdi") \
  X(NewFolder, L"new", L"yeni") \
  X(HistoryModeDiffers, L"The two scans were made in different modes, so part of the difference may come from folders only one of them could read.", L"İki tarama farklı modlarda yapılmış; farkın bir kısmı yalnızca birinin okuyabildiği klasörlerden gelebilir.") \
  X(NoChanges, L"No folder changed by more than 1 MB.", L"1 MB'tan fazla değişen klasör yok.") \
  /* memory */ \
  X(MemoryUsed, L"{0} of {1} in use", L"{1} belleğin {0} kullanımda") \
  X(MemoryAvailable, L"{0} available", L"{0} kullanılabilir") \
  X(MemoryCommit, L"Promised to programs: {0} of {1} (memory plus page file)", L"Programlara ayrılan: {0} / {1} (bellek ve disk belleği dosyası)") \
  X(MemoryFine, L"There is enough free memory. Freeing more would not make this PC faster.", L"Yeterince boş bellek var. Daha fazlasını boşaltmak bilgisayarı hızlandırmaz.") \
  X(MemoryBusy, L"Memory is filling up. Closing a large program you do not need helps most.", L"Bellek doluyor. En çok, işin olmayan büyük bir programı kapatmak işe yarar.") \
  X(MemoryTight, L"Memory is nearly full, so programs may slow down. Close something large from the list.", L"Bellek neredeyse dolu, programlar yavaşlayabilir. Listeden büyük bir şeyi kapat.") \
  X(FreeMemory, L"Free memory", L"Belleği boşalt") \
  X(FreeingMemory, L"Freeing\x2026", L"Boşaltılıyor\x2026") \
  X(FreeMemoryHint, L"Takes memory that background programs are not using right now. They stay open but may stutter briefly when you return to them. The program you used last is left alone.", L"Arka plandaki programların şu an kullanmadığı belleği geri alır. Programlar açık kalır, ama onlara döndüğünde kısa bir takılma olabilir. En son kullandığın programa dokunulmaz.") \
  X(FreeMemoryResult, L"{0} freed: {1} was available before, {2} now.", L"{0} açıldı: önce {1} kullanılabilirdi, şimdi {2}.") \
  X(FreeMemoryNothing, L"No measurable gain. The programs needed that memory and took it back.", L"Ölçülebilir bir kazanç olmadı. Programlar o belleğe ihtiyaç duyup geri aldı.") \
  X(ColProgram, L"Program", L"Program") \
  X(ColProcesses, L"Processes", L"İşlem") \
  X(ColMemory, L"Memory", L"Bellek") \
  X(CloseProgram, L"Close", L"Kapat") \
  X(CloseTitle, L"Close {0}?", L"{0} kapatılsın mı?") \
  X(CloseBody, L"This works like the X button of its windows. The program can still ask you to save your work, and is never forced to quit.", L"Pencerelerindeki X düğmesiyle aynıdır. Program çalışmanı kaydetmeyi sorabilir; hiçbir zaman zorla kapatılmaz.") \
  X(CloseAsked, L"{0} was asked to close. If it stays in the list, it is waiting for you or keeps running in the background.", L"{0} programına kapanması söylendi. Listede kalırsa ya senden yanıt bekliyordur ya da arka planda çalışmayı sürdürüyordur.") \
  X(CloseFailed, L"{0} could not be reached. It may be running as administrator.", L"{0} programına ulaşılamadı. Yönetici olarak çalışıyor olabilir.") \
  X(PartOfWindows, L"part of Windows", L"Windows'un parçası") \
  /* drivers */ \
  X(DriversLoading, L"Reading the list of devices\x2026", L"Aygıt listesi okunuyor\x2026") \
  X(DriversOk, L"All {0} drivers are working.", L"{0} sürücünün hepsi çalışıyor.") \
  X(DriversProblems, L"Devices with a problem: {0}", L"Sorunlu aygıt: {0}") \
  X(DriversHint, L"An old date is not a fault. If everything works, a driver needs no update; graphics drivers are the usual exception.", L"Eski tarih bir hata değildir. Her şey çalışıyorsa sürücüyü güncellemek gerekmez; genelde tek istisna ekran kartı sürücüsüdür.") \
  X(CheckUpdates, L"Ask Windows Update", L"Windows Update'e sor") \
  X(CheckingUpdates, L"Asking Windows Update. This can take a few minutes\x2026", L"Windows Update'e soruluyor. Birkaç dakika sürebilir\x2026") \
  X(UpdatesNone, L"Windows Update has no newer driver for this PC.", L"Windows Update'te bu bilgisayar için daha yeni sürücü yok.") \
  X(UpdatesFound, L"Drivers offered by Windows Update: {0}", L"Windows Update'in önerdiği sürücü: {0}") \
  X(UpdatesFailed, L"Windows Update did not answer (error {0}).", L"Windows Update yanıt vermedi (hata {0}).") \
  X(OpenUpdates, L"Open optional updates", L"İsteğe bağlı güncellemeleri aç") \
  X(OpenDeviceManager, L"Device Manager", L"Aygıt Yöneticisi") \
  X(OpenVendorPage, L"Open the maker's download page", L"Üreticinin indirme sayfasını aç") \
  X(ShowMicrosoftDrivers, L"Also show Windows' own drivers", L"Windows'un kendi sürücülerini de göster") \
  X(ColDevice, L"Device", L"Aygıt") \
  X(ColProvider, L"Provider", L"Sağlayan") \
  X(ColVersion, L"Version", L"Sürüm") \
  X(ColDriverDate, L"Date", L"Tarih") \
  X(ProblemDisabled, L"Turned off", L"Devre dışı bırakılmış") \
  X(ProblemNoDriver, L"No driver installed", L"Sürücüsü kurulu değil") \
  X(ProblemRestart, L"Needs a restart", L"Yeniden başlatma gerekiyor") \
  X(ProblemFailed, L"The device or its driver failed (code {0})", L"Aygıt ya da sürücüsü çalışmadı (kod {0})") \
  X(ProblemUnplugged, L"Not present, usually harmless", L"Takılı değil, genelde zararsız") \
  X(ProblemOther, L"Reported a problem (code {0})", L"Sorun bildirdi (kod {0})") \
  /* settings */ \
  X(SetLanguage, L"Language", L"Dil") \
  X(SetTheme, L"Theme", L"Tema") \
  X(ThemeSystem, L"Same as Windows", L"Windows ile aynı") \
  X(ThemeLight, L"Light", L"Açık") \
  X(ThemeDark, L"Dark", L"Koyu") \
  X(SetSpeed, L"Scan speed", L"Tarama hızı") \
  X(SpeedGentle, L"Gentle", L"Nazik") \
  X(SpeedFast, L"Fast", L"Hızlı") \
  X(SpeedHint, L"Gentle uses few threads at the lowest priority, so you can keep working or playing.", L"Nazik mod en düşük öncelikte az sayıda iş parçacığı kullanır; çalışmaya ya da oynamaya devam edebilirsin.") \
  X(SetUnusedAfter, L"Call something unused after", L"Şu kadar süre kullanılmayanı öner") \
  X(DaysN, L"{0} days", L"{0} gün") \
  X(SetHistory, L"Scan history", L"Tarama geçmişi") \
  X(ClearHistory, L"Delete history", L"Geçmişi sil") \
  X(HistorySize, L"{0} scans, {1}", L"{0} tarama, {1}") \
  X(SetAi, L"AI assistants (MCP)", L"Yapay zekâ bağlantısı (MCP)") \
  X(SetAiHint, L"An assistant such as Claude can look at your disks through Dilim and say what could go. It can only read names, sizes and dates; it cannot open, change or delete files. Its suggestions appear under Cleanup, and only you can delete. File and folder names are sent to the assistant you connect.", L"Claude gibi bir yapay zekâ, disklerine Dilim üzerinden bakıp nelerin silinebileceğini söyleyebilir. Yalnızca ad, boyut ve tarihleri okur; dosya açamaz, değiştiremez, silemez. Önerileri Temizlik sayfasında görünür, silmeyi yalnızca sen yaparsın. Dosya ve klasör adları, bağladığın yapay zekâya gönderilir.") \
  X(CopyClaudeCode, L"Copy command for Claude Code", L"Claude Code komutunu kopyala") \
  X(CopyMcpJson, L"Copy settings for other apps", L"Diğer uygulamalar için ayarı kopyala") \
  X(Copied, L"Copied", L"Kopyalandı") \
  X(SetPrivacy, L"Dilim has no background service, does not start with Windows and sends nothing anywhere. Only the driver check goes online, through Windows Update and only when you click it. An AI assistant sees file names only if you connect one.", L"Dilim arka planda servis çalıştırmaz, Windows ile başlamaz ve hiçbir yere veri göndermez. Yalnızca sürücü denetimi, sen tıklayınca, Windows Update üzerinden internete çıkar. Bir yapay zekâ, dosya adlarını yalnızca sen bağlarsan görür.")
// clang-format on

enum class S : uint16_t {
#define X(id, en, tr) id,
    DILIM_STRINGS(X)
#undef X
        Count
};

enum class Language : uint8_t { English, Turkish };
void setLanguage(Language l);
Language language();
const wchar_t* tr(S id);
const wchar_t* tr(S id, Language l);
std::wstring format(const wchar_t* pattern, std::initializer_list<std::wstring_view> args);
inline std::wstring trf(S id, std::initializer_list<std::wstring_view> args) { return format(tr(id), args); }

// Text that is translated when it is shown, not when it is created.
struct Text {
    S id = S::Count;
    std::vector<std::wstring> args;
    explicit operator bool() const { return id != S::Count; }
    std::wstring str() const;
};

}  // namespace dilim
