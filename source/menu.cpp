/****************************************************************************
 * WiiMC
 * Tantric 2009-2012
 *
 * menu.cpp
 * Menu flow routines - handles all menu logic
 ***************************************************************************/

#include <gccore.h>
#include <ogcsys.h>
#include <ogc/es.h>
#include <ogc/conf.h>
#include <stdio.h>
#include <unistd.h>
#include <sys/iosupport.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <ctype.h>
#include <map>
#include <libexif/exif-data.h>
#include <wiikeyboard/keyboard.h>
#include <wiiuse/wpad.h>
#include <di/di.h>
#include <iso9660.h>
#include <ogc/lwp_watchdog.h>
#include <ogc/machine/processor.h>
#include <dirent.h>

#include "libwiigui/gui.h"
#include "menu.h"
#include "wiimc.h"
#include "settings.h"
#include "fileop.h"
#include "input.h"
#include "networkop.h"
#include "musicplaylist.h"
#include "filebrowser.h"
#include "utils/gettext.h"
#include "utils/http.h"
#include "utils/youtube.h"
#include "mplayer/stream/tls_socket.h"
extern "C" {
}
#include "utils/playlog.h"
#include "filelist.h"

extern "C" {
#include "mplayer/stream/url.h"
}

u32 getipbyname(char *domain)
{
	//Care should be taken when using net_gethostbyname,
	//it returns a static buffer which makes it not threadsafe
	struct hostent *host = net_gethostbyname(domain);

	if(host == NULL) {
		return 0;
	}

	u32 *ip = (u32*)host->h_addr_list[0];
	return *ip;
}

#define THREAD_SLEEP 	200
#define GSTACK 			(16384)
#define GUITH_STACK 	(16384)

static u8 guistack[GSTACK] ATTRIBUTE_ALIGN (32);
static u8 progressstack[GUITH_STACK] ATTRIBUTE_ALIGN (32);
static u8 screensaverstack[GUITH_STACK] ATTRIBUTE_ALIGN (32);
static u8 creditsstack[GUITH_STACK] ATTRIBUTE_ALIGN (32);

extern char streamtitle[128]; // ICY data (http.c)
extern char streamurl[128]; // ICY data (http.c)
extern char streamname[128]; // ICY data (http.c)
extern int streamtitle_changed;
extern int streamurl_changed;
extern int streamname_changed;
extern int wii_error; // to display a specific error when loading fails

// frequently used objects

static GuiImageData *bg = NULL;
static GuiImageData *navDivider = NULL;
static GuiImageData *btnBottom = NULL;
static GuiImageData *btnBottomOver = NULL;
static GuiImageData *arrowRightSmall = NULL;
static GuiImageData *pointer[4] = { NULL, NULL, NULL, NULL };
static const u8 *pointerImg[4] = { NULL, NULL, NULL, NULL };
static const u8 *pointerGrabImg[4] = { NULL, NULL, NULL, NULL };
static GuiImageData *throbber = NULL;
static GuiImageData *progressLeft = NULL;
static GuiImageData *progressMid = NULL;
static GuiImageData *progressRight = NULL;
static GuiImageData *progressEmpty = NULL;
static GuiImageData *progressShortEmpty = NULL;
static GuiImageData *progressLongEmpty = NULL;
static GuiImageData *progressLine = NULL;
static GuiImageData *volumeTop = NULL;
static GuiImageData *volumeMid = NULL;
static GuiImageData *volumeBottom = NULL;
static GuiImageData *volumeEmpty = NULL;
static GuiImageData *volumeLine = NULL;
static GuiImage *disabled = NULL;
static GuiTrigger *trigA = NULL;
static GuiTrigger *trigHeldA = NULL;
static GuiTrigger *trigB = NULL;
static GuiTrigger *trigLeft = NULL;
static GuiTrigger *trigRight = NULL;
static GuiTrigger *trigUp = NULL;
static GuiTrigger *trigDown = NULL;
static GuiTrigger *trigMinus = NULL;
static GuiTrigger *trigPlus = NULL;

static GuiImage *videoImg = NULL;
static GuiButton *videosBtn = NULL;
static GuiButton *musicBtn = NULL;
static GuiButton *dvdBtn = NULL;
static GuiButton *onlineBtn = NULL;
static GuiButton *settingsBtn = NULL;
static GuiButton *searchBtn = NULL;
static bool ytSearchRequested = false;
static GuiButton *accountBtn = NULL;
static bool ytAccountRequested = false;
static bool ytUploadRequested = false;
static GuiButton *uploadBtn = NULL;
static GuiImage *uploadBg = NULL;
static GuiImage *uploadBgO = NULL;
static GuiText *uploadTxt = NULL;
static bool ytShortsRequested = false;
static bool ytPostsRequested = false;
static GuiImage *accountBtnImg = NULL;
static GuiImage *accountBtnOverImg = NULL;
static GuiImage *accountBtnInImg = NULL;
static GuiImage *accountBtnInOverImg = NULL;
static GuiTooltip *accountBtnTip = NULL;
static GuiText *accountNameTxt = NULL;
static GuiImageData *accountIcon = NULL;
static GuiImageData *accountIconOver = NULL;
static GuiImageData *accountIconIn = NULL;
static GuiImageData *accountIconInOver = NULL;
static GuiImageData *accountAvatarData = NULL;
static GuiImage *accountAvatarImg = NULL;
static char loadedAvatarUrl[256] = {0};

static GuiImage *videosBtnImg = NULL;
static GuiImage *videosBtnOnImg = NULL;
static GuiImage *musicBtnImg = NULL;
static GuiImage *musicBtnOnImg = NULL;
static GuiImage *dvdBtnImg = NULL;
static GuiImage *dvdBtnOnImg = NULL;
static GuiImage *onlineBtnImg = NULL;
static GuiImage *onlineBtnOnImg = NULL;
static GuiImage *settingsBtnImg = NULL;
static GuiImage *settingsBtnOnImg = NULL;
static GuiImage *searchBtnImg = NULL;
static GuiImage *searchBtnOnImg = NULL;
static GuiImage *searchBtnOverImg = NULL;
static GuiImage *searchBtnHighlightImg = NULL;
static GuiTooltip *searchBtnTip = NULL;
static GuiImageData *searchIcon = NULL;
static GuiImageData *searchIconOver = NULL;
static GuiImageData *searchIconOn = NULL;

static GuiButton *logoBtn = NULL;
static GuiWindow *mainWindow = NULL;
static GuiWindow *menuWindow = NULL;
static GuiWindow *mplayerWindow = NULL;
static GuiText *settingText = NULL;
static GuiText *settingText2 = NULL;
static GuiText *nowPlaying = NULL;

// actionbar

static GuiText *statusText = NULL;

static GuiWindow *videobar = NULL;
static GuiWindow *audiobar = NULL;
static GuiWindow *audiobar2 = NULL;

static GuiImageData *actionbarLeft = NULL;
static GuiImageData *actionbarMid = NULL;
static GuiImageData *actionbarRight = NULL;
static GuiImageData *actionbarBackward = NULL;
static GuiImageData *actionbarPause = NULL;
static GuiImageData *actionbarPlay = NULL;
static GuiImageData *actionbarForward = NULL;
static GuiImageData *actionbarRotate = NULL;
static GuiImageData *actionbarSingle = NULL;
static GuiImageData *actionbarContinuous = NULL;
static GuiImageData *actionbarShuffle = NULL;
static GuiImageData *actionbarLoop = NULL;
static GuiImageData *actionbarPlaylist = NULL;
static GuiImageData *actionbarClose = NULL;
static GuiImageData *actionbarVolume = NULL;
static GuiImageData *actionbarThrough = NULL;

static GuiImage *videobarLeftImg = NULL;
static GuiImage *videobarMidImg = NULL;
static GuiImage *videobarRightImg = NULL;
static GuiImage *videobarProgressImg = NULL;
static GuiImage *videobarProgressLeftImg = NULL;
static GuiImage *videobarProgressMidImg = NULL;
static GuiImage *videobarProgressLineImg = NULL;
static GuiImage *videobarProgressRightImg = NULL;
static GuiImage *videobarVolumeImg = NULL;
static GuiImage *videobarVolumeLevelImg = NULL;
static GuiImage *videobarVolumeLevelTopImg = NULL;
static GuiImage *videobarVolumeLevelMidImg = NULL;
static GuiImage *videobarVolumeLevelLineImg = NULL;
static GuiImage *videobarVolumeLevelBottomImg = NULL;
static GuiImage *videobarBackwardImg = NULL;
static GuiImage *videobarPauseImg = NULL;
static GuiImage *videobarForwardImg = NULL;

static GuiTooltip *videobarVolumeTip = NULL;
static GuiTooltip *videobarBackwardTip = NULL;
static GuiTooltip *videobarPauseTip = NULL;
static GuiTooltip *videobarForwardTip = NULL;

static GuiButton *videobarProgressBtn = NULL;
static GuiButton *videobarVolumeBtn = NULL;
static GuiButton *videobarVolumeLevelBtn = NULL;
static GuiButton *videobarBackwardBtn = NULL;
static GuiButton *videobarPauseBtn = NULL;
static GuiButton *videobarForwardBtn = NULL;
static GuiButton *videobarMoreBtn = NULL;
static GuiImage *videobarMoreBg = NULL;
static GuiImage *videobarMoreBgO = NULL;
static GuiText *videobarMoreTxt = NULL;
static volatile bool g_videoMoreRequested = false;

static GuiText *videobarTime = NULL;
static GuiText *videobarDropped = NULL;
static GuiText *videobarMemory = NULL;
static GuiText *videobarFPS = NULL;

static GuiText *fileYear = NULL;
static GuiText *fileInfo = NULL;

static GuiImage *audiobarLeftImg = NULL;
static GuiImage *audiobarMidImg = NULL;
static GuiImage *audiobarRightImg = NULL;
static GuiImage *audiobarProgressImg = NULL;
static GuiImage *audiobarProgressLeftImg = NULL;
static GuiImage *audiobarProgressMidImg = NULL;
static GuiImage *audiobarProgressLineImg = NULL;
static GuiImage *audiobarProgressRightImg = NULL;
static GuiImage *audiobarPlaylistImg = NULL;
static GuiImage *audiobarBackwardImg = NULL;
static GuiImage *audiobarPauseImg = NULL;
static GuiImage *audiobarForwardImg = NULL;
static GuiImage *audiobarModeImg = NULL;
static GuiImage *audiobarVolumeImg = NULL;
static GuiImage *audiobarVolumeLevelImg = NULL;
static GuiImage *audiobarVolumeLevelTopImg = NULL;
static GuiImage *audiobarVolumeLevelMidImg = NULL;
static GuiImage *audiobarVolumeLevelLineImg = NULL;
static GuiImage *audiobarVolumeLevelBottomImg = NULL;

static GuiTooltip *audiobarPlaylistTip = NULL;
static GuiTooltip *audiobarBackwardTip = NULL;
static GuiTooltip *audiobarPauseTip = NULL;
static GuiTooltip *audiobarForwardTip = NULL;
static GuiTooltip *audiobarModeTip = NULL;
static GuiTooltip *audiobarVolumeTip = NULL;

static GuiButton *audiobarProgressBtn = NULL;
static GuiButton *audiobarPlaylistBtn = NULL;
static GuiButton *audiobarBackwardBtn = NULL;
static GuiButton *audiobarPauseBtn = NULL;
static GuiButton *audiobarForwardBtn = NULL;
static GuiButton *audiobarModeBtn = NULL;
static GuiButton *audiobarVolumeBtn = NULL;
static GuiButton *audiobarVolumeLevelBtn = NULL;

static GuiText *audiobarNowPlaying[4] = { NULL, NULL, NULL, NULL };
static GuiButton *audiobarNowPlayingBtn = NULL;
bool nowPlayingSet = false;

static GuiImage *navDividerImg = NULL;
static GuiImage *bgImg = NULL;
static GuiTooltip *logoBtnTip = NULL;
static GuiImageData *logo = NULL;
static GuiImage *logoBtnImg = NULL;
static GuiImageData *navHighlight = NULL;
static GuiImageData *videos = NULL;
static GuiImageData *videosOver = NULL;
static GuiImageData *videosOn = NULL;
static GuiImageData *music = NULL;
static GuiImageData *musicOver = NULL;
static GuiImageData *musicOn = NULL;
static GuiImageData *dvd = NULL;
static GuiImageData *dvdOver = NULL;
static GuiImageData *dvdOn = NULL;
static GuiImageData *online = NULL;
static GuiImageData *onlineOver = NULL;
static GuiImageData *onlineOn = NULL;
static GuiImageData *settings = NULL;
static GuiImageData *settingsOver = NULL;
static GuiImageData *settingsOn = NULL;
static GuiTooltip *videosBtnTip = NULL;
static GuiImage *videosBtnOverImg = NULL;
static GuiImage *videosBtnHighlightImg = NULL;
static GuiTooltip *musicBtnTip = NULL;
static GuiImage *musicBtnOverImg = NULL;
static GuiImage *musicBtnHighlightImg = NULL;
static GuiTooltip *dvdBtnTip = NULL;
static GuiImage *dvdBtnOverImg = NULL;
static GuiImage *dvdBtnHighlightImg = NULL;
static GuiTooltip *onlineBtnTip = NULL;
static GuiImage *onlineBtnOverImg = NULL;
static GuiImage *onlineBtnHighlightImg = NULL;
static GuiTooltip *settingsBtnTip = NULL;
static GuiImage *settingsBtnOverImg = NULL;
static GuiImage *settingsBtnHighlightImg = NULL;

int menuCurrent = -1;
static int menuPrevious = MENU_BROWSE_VIDEOS;
static int menuUndo = MENU_BROWSE_VIDEOS;
static int netEditIndex = 0; // current index of FTP/SMB share being edited

// threads
static lwp_t guithread = LWP_THREAD_NULL;
static lwp_t progressthread = LWP_THREAD_NULL;
static lwp_t screensaverthread = LWP_THREAD_NULL;
static lwp_t creditsthread = LWP_THREAD_NULL;
static lwp_t thumbthread = LWP_THREAD_NULL;

static int progressThreadHalt = 0;
static int screensaverThreadHalt = 0;
static int creditsThreadHalt = 0;
static int thumbThreadHalt = 0;

static int guiHalt = 0;
static bool guiShutdown = true;
static int showProgress = 0;

static char progressTitle[100];
static char progressMsg[200];
static int progressDone = 0;
static int progressTotal = 0;

bool menuMode = 0; // 0 - normal GUI, 1 - GUI for MPlayer
static int slideshow = 0; // slideshow mode
static u64 ssTimer = 0;
static u64 ssTimer_2 = 0; // banner ss
u16 cnt_tes = 0;
static vu32* HW_VIDIM = (vu32*)0xCD80001C;
bool dontdim = false;

bool isUpdateArt = false; // Start looking for new art.
bool update_art = false; // Removes current art.
bool ssUpdateArt = false; // Sigh
static u64 artTimer = 0;
bool artFirst = true; // is static (well... is it?)
static bool hide_onlinemediafolder = false;
extern bool isDynamic;
int isRepeat = 0;
extern char curTheme[];
extern int cover_fade;
extern int forceArtVal;
extern bool hide240p;
extern bool hide576p;

static void UpdateMenuImages(int oldBtn, int newBtn);
static void ChangeMenu(int menu);

static GuiButton *tvBtn = NULL;
static GuiImageData *tvIcon = NULL;
static GuiImageData *tvIconOver = NULL;
static GuiImage *tvBtnImg = NULL;
static GuiImage *tvBtnOverImg = NULL;
static GuiTooltip *tvBtnTip = NULL;

static GuiButton *railHomeBtn = NULL;
static GuiButton *railFireBtn = NULL;
static GuiButton *railShortsBtn = NULL;
static GuiButton *railMusicBtn = NULL;
static GuiButton *railGamingBtn = NULL;
static GuiImageData *railLiveData = NULL, *railLiveDarkData = NULL;
static GuiImage *railLiveImg = NULL, *railLiveDarkImg = NULL, *railLiveOverBg = NULL;
static GuiTooltip *railLiveTip = NULL;
static GuiButton *railLiveBtn = NULL;

static GuiImageData *railPostsData = NULL, *railPostsDarkData = NULL;
static GuiImage *railPostsImg = NULL, *railPostsDarkImg = NULL, *railPostsOverBg = NULL;
static GuiTooltip *railPostsTip = NULL;
static GuiButton *railPostsBtn = NULL;
static GuiImageData *topBellData = NULL, *topSubsData = NULL, *topVideoData = NULL;
static GuiImage *topBellImg = NULL, *topBellBg = NULL, *topBellBgO = NULL, *topBellBadgeBg = NULL;
static GuiText *topBellBadgeTxt = NULL;
static GuiButton *topBellBtn = NULL;
static GuiImage *topSubsImg = NULL, *topSubsBg = NULL, *topSubsBgO = NULL;
static GuiButton *topSubsBtn = NULL;
static bool ytBellRequested = false;
static bool ytSubsRequested = false;
static bool ytCreateMenuRequested = false;
static GuiImageData *railHomeData = NULL;
static GuiImageData *railHomeDarkData = NULL;
static GuiImageData *railFireData = NULL;
static GuiImageData *railFireDarkData = NULL;
static GuiImageData *railShortsData = NULL;
static GuiImageData *railShortsDarkData = NULL;
static GuiImageData *railMusicData = NULL;
static GuiImageData *railMusicDarkData = NULL;
static GuiImageData *railGamingData = NULL;
static GuiImageData *railGamingDarkData = NULL;
static GuiImage *railHomeImg = NULL;
static GuiImage *railHomeDarkImg = NULL;
static GuiImage *railHomeOverBg = NULL;
static GuiImage *railFireImg = NULL;
static GuiImage *railFireDarkImg = NULL;
static GuiImage *railFireOverBg = NULL;
static GuiImage *railShortsImg = NULL;
static GuiImage *railShortsDarkImg = NULL;
static GuiImage *railShortsOverBg = NULL;
static GuiImage *railMusicImg = NULL;
static GuiImage *railMusicDarkImg = NULL;
static GuiImage *railMusicOverBg = NULL;
static GuiImage *railGamingImg = NULL;
static GuiImage *railGamingDarkImg = NULL;
static GuiImage *railGamingOverBg = NULL;
static GuiTooltip *railHomeTip = NULL;
static GuiTooltip *railFireTip = NULL;
static GuiTooltip *railShortsTip = NULL;
static GuiTooltip *railMusicTip = NULL;
static GuiTooltip *railGamingTip = NULL;

static bool ytTvRequested = false;
static char ytRailFeedQuery[96] = {0};
static char ytRailFeedTitle[64] = {0};

static void TriggerDeviceConnectBtn(void *ptr)
{
	if(!tvBtn || tvBtn->GetState() != STATE_CLICKED) return;
	tvBtn->ResetState();
	ytTvRequested = true;
	if(menuCurrent != MENU_BROWSE_ONLINEMEDIA)
	{
		UpdateMenuImages(menuCurrent, MENU_BROWSE_ONLINEMEDIA);
		ChangeMenu(MENU_BROWSE_ONLINEMEDIA);
	}
}

static void TriggerRailHome(void *ptr)
{
	if(!railHomeBtn || railHomeBtn->GetState() != STATE_CLICKED) return;
	railHomeBtn->ResetState();
	strcpy(ytRailFeedQuery, "popular trending videos 2026");
	strcpy(ytRailFeedTitle, "Recommended");
	if(menuCurrent != MENU_BROWSE_ONLINEMEDIA)
	{
		UpdateMenuImages(menuCurrent, MENU_BROWSE_ONLINEMEDIA);
		ChangeMenu(MENU_BROWSE_ONLINEMEDIA);
	}
}

static void TriggerRailFire(void *ptr)
{
	if(!railFireBtn || railFireBtn->GetState() != STATE_CLICKED) return;
	railFireBtn->ResetState();
	strcpy(ytRailFeedQuery, "trending music videos");
	strcpy(ytRailFeedTitle, "Trending & Popular");
	if(menuCurrent != MENU_BROWSE_ONLINEMEDIA)
	{
		UpdateMenuImages(menuCurrent, MENU_BROWSE_ONLINEMEDIA);
		ChangeMenu(MENU_BROWSE_ONLINEMEDIA);
	}
}

static void TriggerRailMusic(void *ptr)
{
	if(!railMusicBtn || railMusicBtn->GetState() != STATE_CLICKED) return;
	railMusicBtn->ResetState();
	strcpy(ytRailFeedQuery, "official music video");
	strcpy(ytRailFeedTitle, "Music");
	if(menuCurrent != MENU_BROWSE_ONLINEMEDIA)
	{
		UpdateMenuImages(menuCurrent, MENU_BROWSE_ONLINEMEDIA);
		ChangeMenu(MENU_BROWSE_ONLINEMEDIA);
	}
}

static void TriggerRailShorts(void *ptr)
{
	if(!railShortsBtn || railShortsBtn->GetState() != STATE_CLICKED) return;
	railShortsBtn->ResetState();
	ytShortsRequested = true;
	if(menuCurrent != MENU_BROWSE_ONLINEMEDIA)
	{
		UpdateMenuImages(menuCurrent, MENU_BROWSE_ONLINEMEDIA);
		ChangeMenu(MENU_BROWSE_ONLINEMEDIA);
	}
}

static void TriggerRailLive(void *ptr)
{
	if(!railLiveBtn || railLiveBtn->GetState() != STATE_CLICKED) return;
	railLiveBtn->ResetState();
	strcpy(ytRailFeedQuery, "live stream gaming news now");
	strcpy(ytRailFeedTitle, "Live Now");
	if(menuCurrent != MENU_BROWSE_ONLINEMEDIA)
	{
		UpdateMenuImages(menuCurrent, MENU_BROWSE_ONLINEMEDIA);
		ChangeMenu(MENU_BROWSE_ONLINEMEDIA);
	}
}

static void TriggerRailPosts(void *ptr)
{
	if(!railPostsBtn || railPostsBtn->GetState() != STATE_CLICKED) return;
	railPostsBtn->ResetState();
	ytPostsRequested = true;
	if(menuCurrent != MENU_BROWSE_ONLINEMEDIA)
	{
		UpdateMenuImages(menuCurrent, MENU_BROWSE_ONLINEMEDIA);
		ChangeMenu(MENU_BROWSE_ONLINEMEDIA);
	}
}

static void TriggerRailGaming(void *ptr)
{
	if(!railGamingBtn || railGamingBtn->GetState() != STATE_CLICKED) return;
	railGamingBtn->ResetState();
	strcpy(ytRailFeedQuery, "nintendo gaming");
	strcpy(ytRailFeedTitle, "Gaming");
	if(menuCurrent != MENU_BROWSE_ONLINEMEDIA)
	{
		UpdateMenuImages(menuCurrent, MENU_BROWSE_ONLINEMEDIA);
		ChangeMenu(MENU_BROWSE_ONLINEMEDIA);
	}
}


static void UpdateMenuImages(int oldBtn, int newBtn)
{	
	if(oldBtn > MENU_SETTINGS)
		oldBtn = MENU_SETTINGS;
	if(newBtn > MENU_SETTINGS)
		newBtn = MENU_SETTINGS;

	if(oldBtn == newBtn)
		return; // do nothing

	switch(oldBtn)
	{
		case MENU_BROWSE_VIDEOS:
			videosBtn->SetImage(videosBtnImg); break;
		case MENU_BROWSE_MUSIC:
			musicBtn->SetImage(musicBtnImg); break;
		case MENU_DVD:
			dvdBtn->SetImage(dvdBtnImg); break;
		case MENU_BROWSE_ONLINEMEDIA:
			onlineBtn->SetImage(onlineBtnImg); break;
		case MENU_SETTINGS:
			settingsBtn->SetImage(settingsBtnImg); break;
	}

	switch(newBtn)
	{
		case MENU_BROWSE_VIDEOS:
			videosBtn->SetImage(videosBtnOnImg); break;
		case MENU_BROWSE_MUSIC:
			musicBtn->SetImage(musicBtnOnImg); break;
		case MENU_DVD:
			dvdBtn->SetImage(dvdBtnOnImg); break;
		case MENU_BROWSE_ONLINEMEDIA:
			onlineBtn->SetImage(onlineBtnOnImg); break;
		case MENU_SETTINGS:
			settingsBtn->SetImage(settingsBtnOnImg); break;
	}
}

static void SaveFolder()
{
	if(WiiSettings.lockFolders)
		return;

	switch(browser.menu)
	{
		case MENU_BROWSE_VIDEOS:
			strcpy(WiiSettings.videosFolder, browser.dir);
			break;
		case MENU_BROWSE_MUSIC:
			strcpy(WiiSettings.musicFolder, browser.dir);
			break;
		case MENU_BROWSE_ONLINEMEDIA:
			strcpy(WiiSettings.onlinemediaFolder, browser.dir);
			break;
	}
}

static void ChangeMenuNoHistory(int menu)
{
	if(menu == menuCurrent)
		return;

	SaveFolder();
	UpdateMenuImages(menuCurrent, menu);
	menuCurrent = menu;
}

static void ChangeMenu(int menu)
{
	if(menu == menuCurrent)
		return;

	SaveFolder();
	menuUndo = menuPrevious;
	menuPrevious = menuCurrent;
	menuCurrent = menu;
	UpdateMenuImages(menuPrevious, menuCurrent);
}

void UndoChangeMenu()
{
	SaveFolder();
	UpdateMenuImages(menuCurrent, menuPrevious);
	menuCurrent = menuPrevious;
	menuPrevious = menuUndo;
}

static void CloseStartupLogoSplash();
static void ChangeMenu(void *ptr, int menu)
{
	GuiButton *b = (GuiButton *)ptr;
	if(!b) return;
	if(b->GetState() == STATE_CLICKED)
	{
		b->ResetState();
		CloseStartupLogoSplash();
		ChangeMenu(menu);
	}
}

static void ChangeMenuVideos(void *ptr) { ChangeMenu(ptr, MENU_BROWSE_VIDEOS); }
static void ChangeMenuMusic(void *ptr) { ChangeMenu(ptr, MENU_BROWSE_MUSIC); }
static void ChangeMenuDVD(void *ptr) { ChangeMenu(ptr, MENU_DVD); }
static void ChangeMenuOnline(void *ptr) { ChangeMenu(ptr, MENU_BROWSE_ONLINEMEDIA); }
static void TriggerYouTubeSearch(void *ptr)
{
	if(!searchBtn || searchBtn->GetState() != STATE_CLICKED)
		return;
	searchBtn->ResetState();
	ytSearchRequested = true;
	if(menuCurrent != MENU_BROWSE_ONLINEMEDIA)
	{
		UpdateMenuImages(menuCurrent, MENU_BROWSE_ONLINEMEDIA);
		menuPrevious = menuCurrent;
		menuCurrent = MENU_BROWSE_ONLINEMEDIA;
		guiShutdown = true;
	}
}
static void SuspendGui();
static void ResumeGui();
static void UpdateAccountButton()
{
	if(!accountBtn) return;
	if(YouTubeOAuthIsSignedIn())
	{
		YTChannelInfo fetchedCh;
		const YTChannelInfo *ch = YouTubeOAuthGetChannel();
		if((!ch || !ch->loaded || !ch->avatarUrl[0]) && IsNetworkInitialized())
		{
			memset(&fetchedCh, 0, sizeof(fetchedCh));
			if(YouTubeOAuthFetchChannel(&fetchedCh))
				ch = YouTubeOAuthGetChannel();
		}
		if(ch && ch->avatarUrl[0] && (strcmp(ch->avatarUrl, loadedAvatarUrl) != 0 || !accountAvatarImg))
		{
			char *avbuf = (char *)mem2_malloc(65536, MEM2_OTHER);
			if(avbuf)
			{
				u32 ast = 0;
				u32 avn = http_get_auth(ch->avatarUrl, "WiiTube/" APPVERSION, NULL, avbuf, 65536, &ast);
				if(avn <= 64)
					avn = http_get_fast(ch->avatarUrl, avbuf, 65536);
				if(avn <= 64)
					avn = http_request((char *)ch->avatarUrl, NULL, avbuf, 65536, true);
				if(avn > 64)
				{
					GuiImageData *newData = new GuiImageData((u8 *)avbuf, (int)avn, GX_TF_RGBA8);
					if(newData && newData->GetImage())
					{
						strncpy(loadedAvatarUrl, ch->avatarUrl, sizeof(loadedAvatarUrl) - 1);
						loadedAvatarUrl[sizeof(loadedAvatarUrl) - 1] = 0;
						GuiImage *newImg = new GuiImage(newData);
						newImg->SetScale(accountBtnImg->GetWidth(), accountBtnImg->GetHeight());
						SuspendGui();
						accountBtn->SetImage(newImg);
						accountBtn->SetImageOver(newImg);
						if(accountAvatarImg) delete accountAvatarImg;
						if(accountAvatarData) delete accountAvatarData;
						accountAvatarImg = newImg;
						accountAvatarData = newData;
						ResumeGui();
					}
					else if(newData)
					{
						delete newData;
					}
				}
				mem2_free(avbuf, MEM2_OTHER);
			}
		}
		if(accountAvatarImg)
		{
			accountBtn->SetImage(accountAvatarImg);
			accountBtn->SetImageOver(accountAvatarImg);
		}
		else
		{
			accountBtn->SetImage(accountBtnInImg);
			accountBtn->SetImageOver(accountBtnInOverImg);
		}
		if(accountBtnTip) accountBtnTip->SetText((ch && ch->title[0]) ? ch->title : "Account");
		if(accountNameTxt)
		{
			accountNameTxt->SetText((ch && ch->title[0]) ? ch->title : "Account");
			accountNameTxt->SetVisible(true);
			if(uploadBtn) uploadBtn->SetVisible(true);
			if(topBellBtn) topBellBtn->SetVisible(true);
			if(topSubsBtn) topSubsBtn->SetVisible(true);
			if(topBellBadgeBg && topBellBadgeTxt)
			{
				int uc = YouTubeGetUnreadNotificationCount();
				if(uc > 0)
				{
					char nb[8];
					if(uc > 9) strcpy(nb, "9+");
					else snprintf(nb, sizeof(nb), "%d", uc);
					topBellBadgeTxt->SetText(nb);
					topBellBadgeBg->SetVisible(true);
					topBellBadgeTxt->SetVisible(true);
				}
				else
				{
					topBellBadgeBg->SetVisible(false);
					topBellBadgeTxt->SetVisible(false);
				}
			}
		}
	}
	else
	{
		loadedAvatarUrl[0] = 0;
		SuspendGui();
		accountBtn->SetImage(accountBtnImg);
		accountBtn->SetImageOver(accountBtnOverImg);
		if(accountAvatarImg) { delete accountAvatarImg; accountAvatarImg = NULL; }
		if(accountAvatarData) { delete accountAvatarData; accountAvatarData = NULL; }
		ResumeGui();
		if(accountBtnTip) accountBtnTip->SetText("Sign In");
		if(accountNameTxt)
		{
			accountNameTxt->SetText(NULL);
			accountNameTxt->SetVisible(false);
			if(uploadBtn) uploadBtn->SetVisible(false);
			if(topBellBtn) topBellBtn->SetVisible(false);
			if(topSubsBtn) topSubsBtn->SetVisible(false);
			if(topBellBadgeBg) topBellBadgeBg->SetVisible(false);
			if(topBellBadgeTxt) topBellBadgeTxt->SetVisible(false);
		}
	}
}
static void TriggerYouTubeAccount(void *ptr)
{
	if(!accountBtn || accountBtn->GetState() != STATE_CLICKED)
		return;
	accountBtn->ResetState();
	ytAccountRequested = true;
	if(menuCurrent != MENU_BROWSE_ONLINEMEDIA)
	{
		UpdateMenuImages(menuCurrent, MENU_BROWSE_ONLINEMEDIA);
		menuPrevious = menuCurrent;
		menuCurrent = MENU_BROWSE_ONLINEMEDIA;
		guiShutdown = true;
	}
}
static void UploadBtnCallback(void *ptr)
{
	if(!uploadBtn || uploadBtn->GetState() != STATE_CLICKED) return;
	uploadBtn->ResetState();
	ShutoffRumble();
	ytCreateMenuRequested = true;
	if(menuCurrent != MENU_BROWSE_ONLINEMEDIA)
	{
		UpdateMenuImages(menuCurrent, MENU_BROWSE_ONLINEMEDIA);
		menuPrevious = menuCurrent;
		menuCurrent = MENU_BROWSE_ONLINEMEDIA;
		guiShutdown = true;
	}
}
static void TopBellBtnCallback(void *ptr)
{
	if(!topBellBtn || topBellBtn->GetState() != STATE_CLICKED) return;
	topBellBtn->ResetState();
	ShutoffRumble();
	ytBellRequested = true;
	if(menuCurrent != MENU_BROWSE_ONLINEMEDIA)
	{
		UpdateMenuImages(menuCurrent, MENU_BROWSE_ONLINEMEDIA);
		menuPrevious = menuCurrent;
		menuCurrent = MENU_BROWSE_ONLINEMEDIA;
		guiShutdown = true;
	}
}
static void TopSubsBtnCallback(void *ptr)
{
	if(!topSubsBtn || topSubsBtn->GetState() != STATE_CLICKED) return;
	topSubsBtn->ResetState();
	ShutoffRumble();
	ytSubsRequested = true;
	if(menuCurrent != MENU_BROWSE_ONLINEMEDIA)
	{
		UpdateMenuImages(menuCurrent, MENU_BROWSE_ONLINEMEDIA);
		menuPrevious = menuCurrent;
		menuCurrent = MENU_BROWSE_ONLINEMEDIA;
		guiShutdown = true;
	}
}
static void ChangeMenuSettings(void *ptr) { ChangeMenu(ptr, MENU_SETTINGS); }

/****************************************************************************
 * ResumeGui
 *
 * Signals the GUI thread to start, and resumes the thread. This is called
 * after finishing the removal/insertion of new elements, and after initial
 * GUI setup.
 ***************************************************************************/
static void ResumeGui()
{
	if(guithread == LWP_THREAD_NULL || guiShutdown)
		return;

	guiHalt = 0;
	LWP_ResumeThread (guithread);
}

/****************************************************************************
 * SuspendGui
 *
 * Signals the GUI thread to stop, and waits for GUI thread to stop
 * This is necessary whenever removing/inserting new elements into the GUI.
 * This eliminates the possibility that the GUI is in the middle of accessing
 * an element that is being changed.
 ***************************************************************************/
static void SuspendGui()
{
	if(guithread == LWP_THREAD_NULL)
		return;

	guiHalt = 1;

	// wait for thread to finish
	while(!LWP_ThreadIsSuspended(guithread))
		usleep(THREAD_SLEEP);
}

static u64 reloadTimer = 0;
int waitReload = 0;
int getMESS;
static int LoadNewFile();

//bool testBoolean = true;
static bool ssFirst = true;
static int lessPos = 0;
static bool changeDirection = true;
bool bannerSSactive = false;
bool ssIsActive = false; // for tiled rendering in ss
static bool doneSafe = true;
//testing overlay
static void ShowAudioVolumeLevelBar();

static GuiImage *thumbImg;
bool isAnisonFM = false;
bool artSettingsChanged = false; // fixes delay when changing settings in real time.
int thumbHeight = 188;

static void *ScreensaverThread(void *arg)
{
	GuiWindow *oldWindow;

	GuiImageData logoLarge(logo_large_png);
	GuiImage logoLargeImg(&logoLarge);
	logoLargeImg.SetAlignment(ALIGN_LEFT, ALIGN_TOP);
	static int logoReset;

	// This isn't really needed, it also brings a small problem if one changes the style from the gui.
	//GuiWindow w(WiiSettings.screensaverArt == ART_SIDE ? logoLargeImg.GetWidth()-140 : logoLargeImg.GetWidth(),
		//		logoLargeImg.GetHeight()+100);
	//GuiWindow w(logoLargeImg.GetWidth()-140, logoLargeImg.GetHeight()+100);
	GuiWindow w(logoLargeImg.GetWidth(), logoLargeImg.GetHeight()+100);
	if((menuCurrent == MENU_BROWSE_MUSIC && WiiSettings.screensaverArt < ART_FULL) || (menuCurrent == MENU_BROWSE_VIDEOS && WiiSettings.bannerLimit == 0))
		w.Append(&logoLargeImg);
	w.SetPosition(screenwidth/2-w.GetWidth()/2, screenheight/2-w.GetHeight()/2);

	int threadsleep;

	while(1)
	{
		LWP_SuspendThread (screensaverthread);

		if(screensaverThreadHalt == 2)
			break;

		oldWindow = mainWindow;

		SuspendGui();
		audiobar->Remove(audiobarNowPlayingBtn);

		for(int i=1; i < 4; i++)
			audiobarNowPlaying[i]->SetMaxWidth(logoLargeImg.GetWidth());

		w.Append(audiobarNowPlayingBtn);
		audiobarNowPlayingBtn->SetPosition(-8, logoLargeImg.GetHeight()+20);

		static bool correctss;
		oldWindow->Remove(thumbImg);
		if(thumbImg != NULL && audiobarNowPlayingBtn->IsVisible() && WiiSettings.screensaverArt) {
			selectLoadedFile = true;
			FindFile();
			if(foundArt) { // found the file
				w.Append(thumbImg);
				thumbImg->SetAlignment(ALIGN_LEFT, ALIGN_BOTTOM);
				switch(WiiSettings.screensaverArt) {
					case ART_TOP:
						//thumbImg->SetPosition(4, -96); // Type Top
						thumbImg->SetPosition(4, -80);
						
						//banner ss
						//hide text info
						if(menuCurrent == MENU_BROWSE_VIDEOS && WiiSettings.bannerLimit != 0) {
							if(audiobarNowPlayingBtn->IsVisible())
								audiobarNowPlayingBtn->SetVisible(false);
						}
					/*	if(menuCurrent == MENU_BROWSE_VIDEOS && WiiSettings.bannerLimit != 0) {
							thumbImg->SetAlignment(ALIGN_CENTRE, ALIGN_MIDDLE);
							thumbImg->SetPosition(((thumbImg->GetWidth()*thumbImg->GetScaleX())-screenwidth)/2, (448-screenheight)/2);
							thumbImg->SetScale(448, screenheight-32);
							if(audiobarNowPlayingBtn->IsVisible())
								audiobarNowPlayingBtn->SetVisible(false);
							if (CONF_GetAspectRatio() == CONF_ASPECT_16_9) {
								w.SetPosition(586, 170);
							} else
							w.SetPosition(372, 170);
						} */
						break;
					case ART_SIDE:
						//thumbImg->SetPosition(-189, -16); // Type Side
						thumbImg->SetPosition(-189, -2);
						
						// Only do this once per run?
						w.SetPosition(208, 170);
						
						//banner ss
						//hide text info
						if(menuCurrent == MENU_BROWSE_VIDEOS && WiiSettings.bannerLimit != 0) {
							if(audiobarNowPlayingBtn->IsVisible())
								audiobarNowPlayingBtn->SetVisible(false);
						}
						break;
					case ART_FULL:
						thumbImg->SetAlignment(ALIGN_CENTRE, ALIGN_MIDDLE);
						thumbImg->SetPosition(((thumbImg->GetWidth()*thumbImg->GetScaleX())-screenwidth)/2, (448-screenheight)/2);
						thumbImg->SetScale(448, screenheight-32);
						//hide text info
						if(audiobarNowPlayingBtn->IsVisible())
							audiobarNowPlayingBtn->SetVisible(false);
						
						if (CONF_GetAspectRatio() == CONF_ASPECT_16_9) {
							w.SetPosition(586, 170);
						} else
						w.SetPosition(372, 170);
						break;
					case ART_FULL_ALT:
						thumbImg->SetAlignment(ALIGN_CENTRE, ALIGN_MIDDLE);
						thumbImg->SetPosition(((thumbImg->GetWidth()*thumbImg->GetScaleX())-screenwidth)/2, (448-screenheight)/2);
						thumbImg->SetScale(448, screenheight-32);
						//hide text info
						if(audiobarNowPlayingBtn->IsVisible())
							audiobarNowPlayingBtn->SetVisible(false);
						
						if (CONF_GetAspectRatio() == CONF_ASPECT_16_9) {
							w.SetPosition(586, 170);
						} else
						w.SetPosition(372, 170);
						break;
				} // 16:9 messes up width, og 0=T -170=S
				w.Remove(&logoLargeImg);
				dontdim = true;
				correctss = true;
				foundArt = false;
			} else if(menuCurrent == MENU_BROWSE_ONLINEMEDIA && audiobarNowPlayingBtn->IsVisible()) {
				selectLoadedFile = true;
				FindFile();
				//This code only hits if the playing file is not highlighted.
				
				w.Append(thumbImg);
				thumbImg->SetAlignment(ALIGN_LEFT, ALIGN_BOTTOM); // should be bottom, for poster art being of inconsistent size
				switch(WiiSettings.screensaverArt) {
					case ART_TOP:
						//thumbImg->SetPosition(4, -96); // Type Top
						thumbImg->SetPosition(4, -80);
						
						break;
					case ART_SIDE:
						//thumbImg->SetPosition(-189, -16); // Type Side
						thumbImg->SetPosition(-189, -2);
						
						// Only do this once per run?
						w.SetPosition(208, 170);
						break;
					case ART_FULL:
						thumbImg->SetAlignment(ALIGN_CENTRE, ALIGN_MIDDLE);
						thumbImg->SetPosition(((thumbImg->GetWidth()*thumbImg->GetScaleX())-screenwidth)/2, (448-screenheight)/2);
						thumbImg->SetScale(448, screenheight-32);
						//hide text info
						if(audiobarNowPlayingBtn->IsVisible())
							audiobarNowPlayingBtn->SetVisible(false);
						
						if (CONF_GetAspectRatio() == CONF_ASPECT_16_9) {
							w.SetPosition(586, 170);
						} else
						w.SetPosition(372, 170);
						break;
					case ART_FULL_ALT:
						thumbImg->SetAlignment(ALIGN_CENTRE, ALIGN_MIDDLE);
						thumbImg->SetPosition(((thumbImg->GetWidth()*thumbImg->GetScaleX())-screenwidth)/2, (448-screenheight)/2);
						thumbImg->SetScale(448, screenheight-32);
						//hide text info
						if(audiobarNowPlayingBtn->IsVisible())
							audiobarNowPlayingBtn->SetVisible(false);
						
						if (CONF_GetAspectRatio() == CONF_ASPECT_16_9) {
							w.SetPosition(586, 170);
						} else
						w.SetPosition(372, 170);
						break;
				} // 16:9 messes up width, og 0=T -170=S
				w.Remove(&logoLargeImg);
				dontdim = true;
				correctss = true;
				foundArt = false;
			} else if (menuCurrent != MENU_BROWSE_VIDEOS){
				w.Remove(thumbImg);
				if(WiiSettings.screensaverArt < ART_FULL)
					w.Append(&logoLargeImg);
				correctss = false;
			}
		}
		
		if(menuCurrent == MENU_BROWSE_VIDEOS && WiiSettings.bannerLimit != 0) {
			// Prevent file thumbs from appearing in the ss
			thumbImg->SetVisible(false);
			
			// If you select 'no' for cover art in ss, you'll get the logo stuck in the BG.
			w.Remove(&logoLargeImg);
			
			// NOTE: when using this variant of the screensaver, it may be best to disable burn-in reduction.
			
			w.Append(thumbImg);
			thumbImg->SetAlignment(ALIGN_LEFT, ALIGN_MIDDLE);
			thumbImg->SetPosition(((thumbImg->GetWidth()*thumbImg->GetScaleX())-screenwidth)/2, (448-screenheight)/2);
			thumbImg->SetScale(978, 550);
			// Hide text info
			if(audiobarNowPlayingBtn->IsVisible())
				audiobarNowPlayingBtn->SetVisible(false);
		}
		
		if((menuCurrent == MENU_BROWSE_VIDEOS && WiiSettings.bannerLimit == 0 && !thumbImg->IsVisible() && !audiobarNowPlayingBtn->IsVisible() && WiiSettings.screensaverArt < ART_FULL)
			 || !WiiSettings.screensaverArt) {
			w.Remove(thumbImg);
			w.Append(&logoLargeImg);
			correctss = false;
		}
		
		mainWindow = &w;
		ResumeGui();

		while(1)
		{
			//hack for reconnecting audio streams
		/*	if(waitReload && reloadTimer == 0)
				reloadTimer = gettime();
			if(waitReload && loadedFile[0] != 0 && diff_sec(reloadTimer, gettime()) > 6) {
				waitReload = 0;
				reloadTimer = 0;
				
				FindNextFile(true);
				
				//LoadNewFile();
				//it keeps crashing but works sometimes.
				
				//wiiLoadFile(loadedFile, NULL);
			}*/
			//if I could just test with a fake button press
			
			
			threadsleep = 1000*1000*6; // 6 sec
			if(menuCurrent == MENU_BROWSE_VIDEOS && WiiSettings.bannerLimit != 0) {
				//VIDEO_WaitVSync();
			//	threadsleep = 1000*100; //works well, but skippy
				threadsleep = CONF_GetAspectRatio() == CONF_ASPECT_4_3 ? 1000*56 : 1000*100;
				//threadsleep = 0;
			}
		/*	static vu16* const _vigReg = (vu16*)0xCC002030;
			if(*_vigReg == 0x120E || *_vigReg == 0x1107) {
				*_vigReg = 0x1001; //0x1001(30fps), 0x120E(480p60fps) 0x1107(480i60fps)
			}*/
		//	thumbImg->Draw();
		//	Menu_Render();

			while(threadsleep > 0)
			{
				if(screensaverThreadHalt != 0 && doneSafe)
					goto done;
				usleep(THREAD_SLEEP);
				threadsleep -= THREAD_SLEEP;
				
				// For video showcase
			/*	if(userInput[0].pad.btns_d & PAD_TRIGGER_Z) {
					StopMPlayerFile(); // end this song
					while(controlledbygui == 2) // wait for song to end
						usleep(THREAD_SLEEP);
					FindNextFile(true); // find next song
				} */
			/*	if(ssUpdateArt) {
					streamtitle_changed = 1;
					//update_art = true;
					ssUpdateArt = false;
				} */
			}

		//	for(j=1;j<4;++j)
			//	audiobarNowPlaying[j]->GetTextWidth();
			int al;
			int max = 188;
		/*	for(j=1;j<4;++j) {
				if(audiobarNowPlaying[j]->GetTextWidth() > 185) {
					max = audiobarNowPlaying[j]->GetTextWidth();
					break;
				} else {
					max = 185;
					continue;
				}
			}*/
			if(MAX(audiobarNowPlaying[1]->GetTextWidth(), audiobarNowPlaying[2]->GetTextWidth()) > audiobarNowPlaying[3]->GetTextWidth())
				al = MAX(audiobarNowPlaying[1]->GetTextWidth(), audiobarNowPlaying[2]->GetTextWidth());
			else
				al = audiobarNowPlaying[3]->GetTextWidth(); // really grasping at straws here.
			
			// Detect really long titles/artists/albums
			for(int j=1;j<4;++j) {
				if(audiobarNowPlaying[j]->GetTextWidth() > 347)
					al = 336;
			}
			// Current: give me size: 430,507 // Amadeus
			// Limit:   give me size: 340,347
			
			if(al > max)
				max = al;
			
			int x=0,y=0;
/*
			while(x < 30 || x > (screenwidth-w.GetWidth()-30))
				x = (int)(((double)rand() / double(RAND_MAX + 1.0)) * screenwidth);
			while(y < 30 || y > (screenheight-w.GetHeight()-30))
				y = (int)(((double)rand() / double(RAND_MAX + 1.0)) * screenheight);
*/
			if(menuCurrent == MENU_BROWSE_VIDEOS && WiiSettings.bannerLimit != 0) {
				;
			} else {
			if(correctss && WiiSettings.screensaverArt == ART_TOP) {
				while(x < 30 || x > (screenwidth-max-30))
					x = (int)(((double)rand() / double(RAND_MAX + 1.0)) * screenwidth);
				while(y < thumbHeight-72 || y > (screenheight-w.GetHeight()-30))
					y = (int)(((double)rand() / double(RAND_MAX + 1.0)) * screenheight);
			} else if(correctss && WiiSettings.screensaverArt == ART_SIDE) {
				while(x < 210 || x > (screenwidth-max-30))
					x = (int)(((double)rand() / double(RAND_MAX + 1.0)) * screenwidth);
				while(y < thumbHeight-172+30 || y > (screenheight-w.GetHeight()-30))
					y = (int)(((double)rand() / double(RAND_MAX + 1.0)) * screenheight);
			} else {
				while(x < 30 || x > (screenwidth-w.GetWidth()-30))
					x = (int)(((double)rand() / double(RAND_MAX + 1.0)) * screenwidth);
				while(y < 30 || y > (screenheight-w.GetHeight()-30))
					y = (int)(((double)rand() / double(RAND_MAX + 1.0)) * screenheight);
			}
			}
			
			// Sometimes this happens when it shouldn't, fixit
			if(menuCurrent == MENU_BROWSE_VIDEOS && WiiSettings.bannerLimit == 0 && !audiobarNowPlayingBtn->IsVisible() && WiiSettings.screensaverArt < ART_FULL) {
				++logoReset;
				if(logoReset > 1) {
					w.Remove(thumbImg);
				//	if(WiiSettings.screensaverArt != ART_FULL)
						w.Append(&logoLargeImg);
					correctss = false;
					logoReset = 0;
				}
			} else
				logoReset = 0; //check if this fixes it.

			if(menuCurrent == MENU_BROWSE_VIDEOS && WiiSettings.bannerLimit != 0) {
				if (CONF_GetAspectRatio() == CONF_ASPECT_16_9) {
					x = 530;
					y = 170;
				} else {
					x = 420;
					y = 170;
				}
			} else if(WiiSettings.screensaverArt >= ART_FULL && thumbImg != NULL) {
				x = CONF_GetAspectRatio() == CONF_ASPECT_16_9 ? 586 : 372;
				y = 170;
				
				if(WiiSettings.screensaverArt == ART_FULL_ALT)
					x = CONF_GetAspectRatio() == CONF_ASPECT_16_9 ? rand() % (750 + 1 - 422) + 422 :
							rand() % (440 + 1 - 300) + 300;
			}

			if(menuCurrent == MENU_BROWSE_VIDEOS && WiiSettings.bannerLimit != 0) {
				if(!changeDirection)
					++lessPos;
				else
					--lessPos;
				
				if(audiobarNowPlayingBtn->IsVisible())
					audiobarNowPlayingBtn->SetVisible(false);
					//w.Remove(audiobarNowPlayingBtn);
				
				// Hey! This should be a setting
			//	lessPos = 160;
				
				//if(lessPos > 2)
					thumbImg->SetVisible(true);
				w.SetPosition(x-lessPos, y);
			} else
				w.SetPosition(x, y);

			if(WiiSettings.inactivityShutdown > 0 && 
				!(wiiAudioOnly() && !wiiIsPaused()) &&
				diff_sec(ssTimer, gettime()) > (u32)(WiiSettings.inactivityShutdown*3600))
			{
				ExitRequested = true;
				ShutdownRequested = true;
			}
		}
done:
		SuspendGui();
		w.Remove(audiobarNowPlayingBtn);

		//artwork
		w.Remove(thumbImg);

		// To fix cover art appearing in the credits screen, exit immediately.
		if(creditsThreadHalt == 0)
			creditsThreadHalt = 1;
		oldWindow->Append(thumbImg);
		thumbImg->SetAlignment(ALIGN_RIGHT, ALIGN_TOP);
		thumbImg->SetPosition(-33, 91);
		dontdim = false;
		foundArt = false; // doing this in the loop doesn't work right.
		
		//For video tab ss (banner shift)
		ssFirst = true;
		changeDirection = true;
		lessPos = 0;
		bannerSSactive = false;
		ssIsActive = false;
		if(menuCurrent == MENU_BROWSE_VIDEOS && WiiSettings.bannerLimit != 0) {
			thumbImg->SetVisible(false);
		}
		if(!audiobarNowPlayingBtn->IsVisible())
			audiobarNowPlayingBtn->SetVisible(true);

		if(WiiSettings.screensaverArt >= ART_FULL) {
			if (thumbImg->GetWidth() == 256)
				thumbImg->SetScale(256, screenheight-100);
			else
				thumbImg->SetScale(188, screenheight-100);
			
			if(!audiobarNowPlayingBtn->IsVisible() && wiiAudioOnly())
				audiobarNowPlayingBtn->SetVisible(true);
		}

		// Fixes volume bar covered by artwork.
		if(menuCurrent == MENU_BROWSE_MUSIC || (menuCurrent == MENU_BROWSE_ONLINEMEDIA &&
				audiobarNowPlayingBtn->IsVisible() && wiiAudioOnly())) {
			if(creditsThreadHalt != 0)
				oldWindow->Append(audiobar);
		}

		// Check layer order, dolphin fails disconnecting remote in real-time.
		//ShowAudioVolumeLevelBar();

		//dynamic themes
		if(isDynamic) {
			sprintf(curTheme, "%s", "dynamic");
			ChangeTheme();
		}

		if(WiiSettings.screenDim == 1)
			*HW_VIDIM &= ~1 << 7;

		for(int i=1; i < 4; i++)
			audiobarNowPlaying[i]->SetMaxWidth(screenwidth-460);

		audiobar->Append(audiobarNowPlayingBtn);
		audiobarNowPlayingBtn->SetPosition(0, 0);
		mainWindow = oldWindow;
		ResumeGui();
		if(screensaverThreadHalt == 2)
			break;
	}
	return NULL;
}

//for debug
//int test_if_work = 0;

extern "C" {
extern unsigned int *xfb[2];
extern u8 whichfb;
extern bool flip_pending;
}

// Prevent hang if loading a file.
static bool isLoadingFile = false;

static void ResumeScreensaverThread()
{
	if(screensaverthread == LWP_THREAD_NULL || guiShutdown)
		return;
	//else if(menuCurrent > MENU_BROWSE_ONLINEMEDIA)
	//	return;
	else if(isLoadingFile)
		return;

	// quick fade for ss
	if(screensaverThreadHalt) {
		for(int i = 0; i <= 255; i += 25)
		{
			mainWindow->Draw();
			Menu_DrawRectangle(0,0,screenwidth,screenheight,(GXColor){0, 0, 0, i},1);
			Menu_Render();
		}
		for(int j=0;j < 2;++j)
			VIDEO_ClearFrameBuffer (vmode, xfb[j], COLOR_BLACK);
		// Solution for screensaverThreadHalt not always being accurate.
		ssIsActive = true;
		// Avoid undefined behavior by forcing setting off.
		if(!WiiSettings.screensaverArt)
			WiiSettings.bannerLimit = 0;
	}

	screensaverThreadHalt = 0;
	LWP_ResumeThread(screensaverthread);
}

static bool videoPaused;


extern "C" bool DoMPlayerHasActiveCaption()
{
	if(menuMode != 1 || !WiiSettings.ytCaptionsEnabled)
		return false;
	const char *cc = YouTubeGetActiveCaptionText(wiiGetTimePos());
	return (cc && cc[0]);
}

extern "C" void DoMPlayerDrawCaptionOverlay()
{
	if(menuMode != 1 || !WiiSettings.ytCaptionsEnabled)
		return;
	const char *cc = YouTubeGetActiveCaptionText(wiiGetTimePos());
	if(!cc || !cc[0])
		return;

	const int fsize = 18;
	ChangeFontSize(fsize);
	if(!fontSystem[fsize])
		fontSystem[fsize] = new FreeTypeGX(fsize);

	/* Split into up to 2 centered lines for crisp YouTube-style display */
	char line1[160] = {0};
	char line2[160] = {0};
	int len = (int)strlen(cc);
	if(len <= 46)
	{
		strncpy(line1, cc, sizeof(line1) - 1);
	}
	else
	{
		int split = -1;
		int mid = len / 2;
		for(int d = 0; d < 20; d++)
		{
			if(mid - d > 8 && cc[mid - d] == ' ') { split = mid - d; break; }
			if(mid + d < len - 4 && cc[mid + d] == ' ') { split = mid + d; break; }
		}
		if(split < 0) split = (len > 46) ? 46 : len;
		if(split >= (int)sizeof(line1)) split = (int)sizeof(line1) - 1;
		memcpy(line1, cc, split);
		line1[split] = 0;
		const char *p2 = cc + split;
		while(*p2 == ' ') p2++;
		strncpy(line2, p2, sizeof(line2) - 1);
	}

	wchar_t *w1 = charToWideChar(line1);
	wchar_t *w2 = line2[0] ? charToWideChar(line2) : NULL;
	int tw1 = w1 ? (int)fontSystem[fsize]->getWidth(w1) : 0;
	int tw2 = w2 ? (int)fontSystem[fsize]->getWidth(w2) : 0;
	int maxW = (tw2 > tw1) ? tw2 : tw1;
	int boxW = maxW + 28;
	if(boxW > screenwidth - 40) boxW = screenwidth - 40;
	if(boxW < 60) boxW = 60;
	int boxH = w2 ? 54 : 32;
	int boxX = (screenwidth - boxW) / 2;
	int boxY = screenheight - 46 - boxH;

	Menu_DrawRectangle(boxX, boxY, boxW, boxH, (GXColor){0, 0, 0, 205}, 1);
	GXColor white = {255, 255, 255, 255};
	u16 st = FTGX_JUSTIFY_CENTER | FTGX_ALIGN_MIDDLE;
	if(w1 && !w2)
	{
		fontSystem[fsize]->drawText(screenwidth / 2, boxY + boxH / 2 + 1, w1, white, st);
	}
	else if(w1 && w2)
	{
		fontSystem[fsize]->drawText(screenwidth / 2, boxY + 16, w1, white, st);
		fontSystem[fsize]->drawText(screenwidth / 2, boxY + 38, w2, white, st);
	}
	if(w1) delete[] w1;
	if(w2) delete[] w2;
}

extern "C" void DoMPlayerGuiDraw()
{
	if(menuMode != 1)
		return;

	mainWindow->Draw();
//	mainWindow->DrawTooltip();

	if(userInput[0].wpad->ir.valid)
		Menu_DrawImg(userInput[0].wpad->ir.x-48, userInput[0].wpad->ir.y-48,
			96, 96, pointer[0]->GetImage(), 0.0f, 1, 1, 255, GX_TF_RGBA8);

	DoRumble(0);
	mainWindow->Update(&userInput[3]);
	mainWindow->Update(&userInput[2]);
	mainWindow->Update(&userInput[1]);
	mainWindow->Update(&userInput[0]);

	if(mainWindow->IsVisible() && wiiInDVDMenu())
	{
		mainWindow->SetVisible(false);
		mainWindow->SetState(STATE_DISABLED);
	}
	else if(!mainWindow->IsVisible() && !wiiInDVDMenu())
	{
		mainWindow->SetVisible(true);
		mainWindow->SetState(STATE_DEFAULT);
		HideVideoVolumeLevelBar();
		statusText->SetVisible(false);
	}

	if(videoPaused != wiiIsPaused())
	{
		videoPaused = !videoPaused;
		if(videoPaused)
		{
			videobarPauseImg->SetImage(actionbarPlay);
			videobarPauseTip->SetText("Play");
		}
		else
		{
			videobarPauseImg->SetImage(actionbarPause);
			videobarPauseTip->SetText("Pause");
		}
	}
}

static bool thumbLoad = false;
int banner_pic = 0;
char banner_path[1024] = { 0 };
extern char onlineBNR[];
extern char onlinePLS[];

//Try to avoid crash when loading files and suddenly starting the SS
//static bool isLoadingFile = false;

/****************************************************************************
 * GuiThread
 *
 * Primary GUI thread to allow GUI to respond to state changes, and draws GUI
 ***************************************************************************/
static void *GuiThread (void *arg)
{
	int i;
	ssTimer = 0;
	ssTimer_2 = 0;
	u32 bannerTimer = 16;
	if(CONF_GetAspectRatio() == CONF_ASPECT_16_9)
		bannerTimer = 14;

	while(1)
	{
		if(guiHalt == 1)
			LWP_SuspendThread(guithread);

		if(guiHalt == 2)
			break;

		//Tiled rendering might be out of the question pero que tal para el screensaver??
		//if(!screensaverThreadHalt) {
		//if(ssIsActive && menuCurrent == MENU_BROWSE_VIDEOS) { //works well to avoid rare crash in music tab.
		if(CONF_GetAspectRatio() == CONF_ASPECT_16_9 && ssIsActive) {
		if(vmode->fbWidth == 640) {
			vmode->fbWidth = 720;
			vmode->viWidth = 720;
			for(int j=0;j < 2;++j)
				VIDEO_ClearFrameBuffer (vmode, xfb[j], COLOR_BLACK);
			GX_SetViewport(1.0f/24.0f,1.0f/24.0f,vmode->fbWidth,vmode->efbHeight,0,1);
			f32 yscale = GX_GetYScaleFactor(vmode->efbHeight,vmode->xfbHeight);
			u32 xfbHeight = GX_SetDispCopyYScale(yscale);
			GX_SetScissor(0,0,vmode->fbWidth,vmode->efbHeight);
			GX_SetDispCopySrc(0,0,vmode->fbWidth,vmode->efbHeight);
			//GX_SetDispCopySrc(0, 0, ((640) + 15) & ~15, vmode->efbHeight);
			GX_SetDispCopyDst(vmode->fbWidth,xfbHeight);
			GX_SetFieldMode(GX_DISABLE,((vmode->viHeight==2*vmode->xfbHeight)?GX_ENABLE:GX_DISABLE));
			GX_Flush();
			SetVIscale();
		}
		UpdatePads();
		mainWindow->Update(&userInput[3]);
		mainWindow->Update(&userInput[2]);
		mainWindow->Update(&userInput[1]);
		mainWindow->Update(&userInput[0]);
		
		GX_SetZMode(GX_TRUE, GX_LEQUAL, GX_TRUE);
		GX_SetColorUpdate(GX_TRUE);
		GX_DrawDone();
		if (flip_pending) {
			VIDEO_SetNextFramebuffer(xfb[whichfb]);
			VIDEO_Flush();
			whichfb ^= 1;
			flip_pending = false;
			VIDEO_WaitVSync();
		}
		int half_ht = vmode->efbHeight; // >> 2 causes trouble, but let's not do height.
		int half_wh = vmode->fbWidth / 2;
		bool pad_wh = (half_wh / 8) % 2;
		int corr_wh = half_wh + (8 * pad_wh);
		int y = 0;
		for (int x = 0; x < 2; x++)
		{
			int hor_offset = (half_wh - (8 * pad_wh)) * x;

			GX_SetScissor(hor_offset, half_ht * y, corr_wh + ((8 * pad_wh) * x), half_ht);
			GX_SetScissorBoxOffset(hor_offset, half_ht * y);
			GX_SetDispCopySrc(0, 0, corr_wh, half_ht);

			//! render everything
			mainWindow->Draw();

		if(mainWindow->GetState() != STATE_DISABLED)
		{
			if(userInput[0].wpad->btns_d & (WPAD_BUTTON_1 | WPAD_CLASSIC_BUTTON_X) ||
				userInput[0].pad.btns_d & PAD_TRIGGER_R || userInput[0].cpad.data.down & CTR_BUTTON_R)
			{
				int newMenu = menuCurrent + 1;
				if(newMenu == MENU_DVD && WiiSettings.dvdDisabled)
					newMenu++;
				if(newMenu > MENU_SETTINGS)
					newMenu = MENU_BROWSE_VIDEOS;
				
				// GC controller can crash if screensaver is active.
				if(screensaverThreadHalt != 0)
					ChangeMenu(newMenu);
			}
			else if(userInput[0].wpad->btns_d & (WPAD_BUTTON_2 | WPAD_CLASSIC_BUTTON_Y) ||
					userInput[0].pad.btns_d & PAD_TRIGGER_L || userInput[0].cpad.data.down & CTR_BUTTON_L)
			{
				int newMenu = menuCurrent - 1;
				if(newMenu == MENU_DVD && WiiSettings.dvdDisabled)
					newMenu--;
				if(newMenu < MENU_BROWSE_VIDEOS)
					newMenu = MENU_SETTINGS;
				
				// GC controller can crash if screensaver is active.
				if(screensaverThreadHalt != 0)
					ChangeMenu(newMenu);
			}
		}

            u32 xfb_offset = (((vmode->fbWidth * VI_DISPLAY_PIX_SZ) * (vmode->xfbHeight / 2)) * y) + ((half_wh * VI_DISPLAY_PIX_SZ) * x);
			GX_CopyDisp((void *)((u32)xfb[whichfb] + xfb_offset), GX_TRUE);
		}
		//VIDEO_SetNextFramebuffer(xfb[whichfb]);
		//VIDEO_Flush();
	}
	else
	{
		//Switch back if needed
		if(vmode->fbWidth == 720) {
			vmode->fbWidth = 640;
		//	vmode->viWidth = Settings.viWidth;
			GX_SetScissorBoxOffset(0, 0);
			GX_SetViewport(1.0f/24.0f,1.0f/24.0f,vmode->fbWidth,vmode->efbHeight,0,1);
			f32 yscale = GX_GetYScaleFactor(vmode->efbHeight,vmode->xfbHeight);
			u32 xfbHeight = GX_SetDispCopyYScale(yscale);
			GX_SetScissor(0,0,vmode->fbWidth,vmode->efbHeight);
			GX_SetDispCopySrc(0,0,vmode->fbWidth,vmode->efbHeight);
			//GX_SetDispCopySrc(0, 0, ((640) + 15) & ~15, vmode->efbHeight);
			GX_SetDispCopyDst(vmode->fbWidth,xfbHeight);
			GX_SetFieldMode(GX_DISABLE,((vmode->viHeight==2*vmode->xfbHeight)?GX_ENABLE:GX_DISABLE));
			GX_Flush();
			if(WiiSettings.viWidth == 1)
				SetVIscale();
			else
				SetVIscaleback();
		}
		
		UpdatePads();
		mainWindow->Draw();

		if (mainWindow->GetState() != STATE_DISABLED)
			mainWindow->DrawTooltip();

		if(userInput[0].wpad->ir.valid)
			Menu_DrawImg(userInput[0].wpad->ir.x-48, userInput[0].wpad->ir.y-48,
				96, 96, pointer[0]->GetImage(), 0.0f, 1, 1, 255, GX_TF_RGBA8);
		
		DoRumble(0);
		mainWindow->Update(&userInput[3]);
		mainWindow->Update(&userInput[2]);
		mainWindow->Update(&userInput[1]);
		mainWindow->Update(&userInput[0]);

		if(mainWindow->GetState() != STATE_DISABLED)
		{
			if(userInput[0].wpad->btns_d & (WPAD_BUTTON_1 | WPAD_CLASSIC_BUTTON_X) ||
					userInput[0].pad.btns_d & PAD_TRIGGER_R || userInput[0].cpad.data.down & CTR_BUTTON_R)
			{
				int newMenu = menuCurrent + 1;
				if(newMenu == MENU_DVD && WiiSettings.dvdDisabled)
					newMenu++;
				if(newMenu > MENU_SETTINGS)
					newMenu = MENU_BROWSE_VIDEOS;
				
				// GC controller can crash if screensaver is active.
				if(screensaverThreadHalt != 0)
					ChangeMenu(newMenu);
			}
			else if(userInput[0].wpad->btns_d & (WPAD_BUTTON_2 | WPAD_CLASSIC_BUTTON_Y) ||
					userInput[0].pad.btns_d & PAD_TRIGGER_L || userInput[0].cpad.data.down & CTR_BUTTON_L)
			{
				int newMenu = menuCurrent - 1;
				if(newMenu == MENU_DVD && WiiSettings.dvdDisabled)
					newMenu--;
				if(newMenu < MENU_BROWSE_VIDEOS)
					newMenu = MENU_SETTINGS;
				
				// GC controller can crash if screensaver is active.
				if(screensaverThreadHalt != 0)
					ChangeMenu(newMenu);
			}
			else if((userInput[0].wpad->btns_d & (WPAD_BUTTON_MINUS | WPAD_CLASSIC_BUTTON_MINUS)) ||
					(userInput[0].pad.btns_d & PAD_BUTTON_X))
			{
				if(screensaverThreadHalt != 0 && !ytSearchRequested)
				{
					ytSearchRequested = true;
					if(menuCurrent != MENU_BROWSE_ONLINEMEDIA)
					{
						UpdateMenuImages(menuCurrent, MENU_BROWSE_ONLINEMEDIA);
						ChangeMenu(MENU_BROWSE_ONLINEMEDIA);
					}
				}
			}
			else if((userInput[0].wpad->btns_d & (WPAD_BUTTON_PLUS | WPAD_CLASSIC_BUTTON_PLUS)) ||
					(userInput[0].pad.btns_d & PAD_BUTTON_Y))
			{
				if(screensaverThreadHalt != 0 && !ytShortsRequested)
				{
					ytShortsRequested = true;
					if(menuCurrent != MENU_BROWSE_ONLINEMEDIA)
					{
						UpdateMenuImages(menuCurrent, MENU_BROWSE_ONLINEMEDIA);
						ChangeMenu(MENU_BROWSE_ONLINEMEDIA);
					}
				}
			}
		}
		//! render to screen
		Menu_Render();
	}

		//banner ss
		if(ssTimer_2 == 0)
			ssTimer_2 = gettime();

		if((ssFirst && !screensaverThreadHalt && menuCurrent == MENU_BROWSE_VIDEOS && WiiSettings.bannerLimit != 0) ||
		  (!screensaverThreadHalt && menuCurrent == MENU_BROWSE_VIDEOS && WiiSettings.bannerLimit != 0 &&
		     diff_sec(ssTimer_2, gettime()) > bannerTimer)) {
			//cnt_tes++;
			//printf("disIs: %d", cnt_tes);

			//fade-out effect
			for(i = ssFirst ? 255 : 0; i <= 255; i += 15)
			{
				//Avoid the distortion caused in 4:3 mode, the extra resolution
				//isn't useful if the texture has to be scaled.
				
				//don't bother triggering the first fade
				if(ssFirst) {
					doneSafe = true;
					break;
				}
				
				if(CONF_GetAspectRatio() != CONF_ASPECT_16_9) {
					for(i = ssFirst ? 255 : 0; i <= 255; i += 15)
					{
						doneSafe = false;
						mainWindow->Draw();
						Menu_DrawRectangle(0,0,screenwidth,screenheight,(GXColor){0, 0, 0, i},1);
						Menu_Render();
					}
					doneSafe = true;
					break;
				}
				
				GX_SetZMode(GX_TRUE, GX_LEQUAL, GX_TRUE);
				GX_SetColorUpdate(GX_TRUE);
				GX_DrawDone();
				if (flip_pending) {
					VIDEO_SetNextFramebuffer(xfb[whichfb]);
					VIDEO_Flush();
					whichfb ^= 1;
					flip_pending = false;
					VIDEO_WaitVSync();
				}
				
				int half_ht = vmode->efbHeight; // >> 2 causes trouble, but let's not do height.
				int half_wh = vmode->fbWidth / 2;
				bool pad_wh = (half_wh / 8) % 2;
				int corr_wh = half_wh + (8 * pad_wh);
				int y = 0;
				for (int x = 0; x < 2; x++)
				{
					int hor_offset = (half_wh - (8 * pad_wh)) * x;

					GX_SetScissor(hor_offset, half_ht * y, corr_wh + ((8 * pad_wh) * x), half_ht);
					GX_SetScissorBoxOffset(hor_offset, half_ht * y);
					GX_SetDispCopySrc(0, 0, corr_wh, half_ht);

					doneSafe = false;
					mainWindow->Draw();
					Menu_DrawRectangle(0,0,screenwidth,screenheight,(GXColor){0, 0, 0, i},1);

					u32 xfb_offset = (((vmode->fbWidth * VI_DISPLAY_PIX_SZ) * (vmode->xfbHeight / 2)) * y) + ((half_wh * VI_DISPLAY_PIX_SZ) * x);
					GX_CopyDisp((void *)((u32)xfb[whichfb] + xfb_offset), GX_TRUE);
				}
			}
			doneSafe = true;
			
			//old fade-out effect
		/*	for(i = ssFirst ? 255 : 0; i <= 255; i += 15)
			{
				doneSafe = false;
				mainWindow->Draw();
				Menu_DrawRectangle(0,0,screenwidth,screenheight,(GXColor){0, 0, 0, i},1);
				Menu_Render();
			}
			doneSafe = true; */
			// Avoid burn-in reduction to work in video tab ss.
			dontdim = true;
			
			ssFirst = false;
			thumbLoad = true;
			banner_pic = 1;
			bannerSSactive = true;
			// account for drift
			if(changeDirection)
				lessPos = 0;
			changeDirection ^= 1;
			
			thumbImg->SetVisible(false);
			ssTimer_2 = 0;
		}

		if(userInput[0].wpad->data_present > 0 || (userInput[0].pad.btns_d > 0 &&
											userInput[0].pad.btns_d != 0x1000) ||
											userInput[0].pad.stickX < -36 ||
											userInput[0].pad.stickY < -36 ||
											userInput[0].pad.stickX > 36 ||
											userInput[0].pad.stickY > 36 ||
											//3DS Controller
											userInput[0].cpad.data.down > 0)
		{
			if(ssTimer != 0)
			{
				ssTimer = 0;
				screensaverThreadHalt = 1;
			}
		}
		else if(!slideshow)
		{
			if(ssTimer == 0)
				ssTimer = gettime();

			if(diff_sec(ssTimer, gettime()) > (u32)(WiiSettings.screensaverDelay-60)) //-50 for quick test
				ResumeScreensaverThread();
			if(WiiSettings.screenDim == 1 && !dontdim) {
				if(diff_sec(ssTimer, gettime()) > (u32)(WiiSettings.screensaverDelay-60+4)) {
					*HW_VIDIM |= 1 << 7; // Enable dimming
					//*HW_VIDIM |= 1 << 5; //luma = 2
					*HW_VIDIM |= 1 << 4;
					//*HW_VIDIM |= 1 << 3;
					//*HW_VIDIM |= 1 << 2; //chroma = 2
					*HW_VIDIM |= 1 << 1;
					//*HW_VIDIM |= 1 << 0;
				}
			}
		}
		
		// Hack to reconnect radio streams
		if(waitReload && reloadTimer == 0)
			reloadTimer = gettime();
		if(waitReload && loadedFile[0] != 0 && diff_sec(reloadTimer, gettime()) > 72) {
			waitReload = 0;
			reloadTimer = 0;
			
			//if(add_time != 0)
			//	++test_if_work;
			
			//60 doesn't work...
			//65...doesn't work...
			//68...doesn't work...
			//69...works
			//99 secs works but can be better
			
			//LoadNewFile();
			//it keeps crashing but works sometimes.

			//if()
			//	wiiLoadFile("http://shirayuki.org:9200/", NULL);
			//else
			getMESS = 0;
			wiiLoadFile(loadedFile, NULL);
		}

		CheckSleepTimer();

		if(userInput[0].wpad->btns_d & (WPAD_BUTTON_HOME | WPAD_CLASSIC_BUTTON_HOME) ||
				userInput[0].pad.btns_d & PAD_BUTTON_START || userInput[0].cpad.data.down & CTR_BUTTON_START)
			ExitRequested = true; // exit program
			//ResumeScreensaverThread(); // for quicker testing

		if(ExitRequested)
		{
			if(screensaverThreadHalt) {
				for(i = 0; i <= 255; i += 15)
				{
					mainWindow->Draw();
					Menu_DrawRectangle(0,0,screenwidth,screenheight,(GXColor){0, 0, 0, i},1);
					Menu_Render();
				}
			} else {
				for(i = 0; i <= 255; i += 15)
				{
					GX_SetZMode(GX_TRUE, GX_LEQUAL, GX_TRUE);
					GX_SetColorUpdate(GX_TRUE);
					GX_DrawDone();
					if (flip_pending) {
						VIDEO_SetNextFramebuffer(xfb[whichfb]);
						VIDEO_Flush();
						whichfb ^= 1;
						flip_pending = false;
						VIDEO_WaitVSync();
					}
					int half_ht = vmode->efbHeight; // >> 2 causes trouble, but let's not do height.
					int half_wh = vmode->fbWidth / 2;
					bool pad_wh = (half_wh / 8) % 2;
					int corr_wh = half_wh + (8 * pad_wh);
					int y = 0;
					for (int x = 0; x < 2; x++)
					{
						int hor_offset = (half_wh - (8 * pad_wh)) * x;
						GX_SetScissor(hor_offset, half_ht * y, corr_wh + ((8 * pad_wh) * x), half_ht);
						GX_SetScissorBoxOffset(hor_offset, half_ht * y);
						GX_SetDispCopySrc(0, 0, corr_wh, half_ht);

						mainWindow->Draw();
						Menu_DrawRectangle(0,0,screenwidth,screenheight,(GXColor){0, 0, 0, i},1);
						u32 xfb_offset = (((vmode->fbWidth * VI_DISPLAY_PIX_SZ) * (vmode->xfbHeight / 2)) * y) + ((half_wh * VI_DISPLAY_PIX_SZ) * x);
						GX_CopyDisp((void *)((u32)xfb[whichfb] + xfb_offset), GX_TRUE);
					}
				}
			}
			// Turn off dimming on exit
			if(WiiSettings.screenDim == 1)
				*HW_VIDIM &= ~1 << 7;
			// Clean fallback server
			if(hide_onlinemediafolder)
				WiiSettings.onlinemediaFolder[0] = 0;
			
			// Update message board time
			Playlog_Exit();
			
			guiShutdown = true;
			guiHalt = 1;
			ActivateExitThread();
			SaveFolder();
		}
		usleep(THREAD_SLEEP);
	}
	return NULL;
}

extern "C" void ShutdownGui()
{
	if(menuMode == 1) // prevent MPlayer from shutting down OSD
		return;

	guiShutdown = true;
	CancelAction();
	SuspendGui();

	while(menuMode != 1)
	{
		LWP_YieldThread();
		usleep(2000); // yield cleanly so LoadNewFile/MPlayerMenu finish handoff
	}
}

static void ResetText()
{
	LoadLanguage();

	videobar->ResetText();
	audiobar->ResetText();

	if(mainWindow)
		mainWindow->ResetText();
}

static int currentFont = FONT_DEFAULT;
static u8 *ext_font_ttf = NULL;

void ChangeLanguage()
{
	char error[128] = {0};

	if(WiiSettings.language < 7 || WiiSettings.language == LANG_KOREAN)
	{
		char filepath[MAXPATHLEN];
		int newFont = 0;

		switch(WiiSettings.language)
		{
			case LANG_KOREAN:
				if(currentFont == FONT_KOREAN) return;
				sprintf(filepath, "%s/ko.ttf", appPath);
				newFont = FONT_KOREAN;
				break;
		#if 0
			case LANG_JAPANESE:
				if(currentFont == FONT_JAPANESE) return;
				sprintf(filepath, "%s/jp.ttf", appPath);
				newFont = FONT_JAPANESE;
				break;
		#endif
			case LANG_ENGLISH:
			case LANG_SPANISH:
			//case LANG_FRENCH:
				//if(currentFont == FONT_GENERIC) return;
				sprintf(filepath, "%s/def.ttf", appPath);
				newFont = FONT_GENERIC;
				break;
		}

		// try to load font
restart:
		FILE *file = fopen (filepath, "rb");

		if(file)
		{
			fseeko(file,0,SEEK_END);
			u32 loadSize = ftello(file);

			if(loadSize == 0)
			{
				if(remove(filepath) == 0)
				{
					goto restart;
				}
				else
				{
					ErrorPrompt("Error opening font file!");
					goto error;
				}
			}

			if(ext_font_ttf)
			{
				SuspendGui();
				mem2_free(ext_font_ttf, MEM2_EXTFONT);
				ext_font_ttf = NULL;
			}

			if(AddMem2Area(loadSize+1024,MEM2_EXTFONT))
			{
				ext_font_ttf = (u8 *)mem2_memalign(32, loadSize, MEM2_EXTFONT); // can be a problem we have to see how to manage it
				if(ext_font_ttf)
				{
					fseeko(file,0,SEEK_SET);
					fread (ext_font_ttf, 1, loadSize, file);
				}
			}
			fclose(file);

			if(ext_font_ttf)
			{
				SuspendGui();
				DeinitFreeType();

				currentFont = newFont;
				if(InitFreeType(ext_font_ttf, loadSize))
				{
					ResetText();
					ResumeGui();
					return;
				}
				else
				{
					sprintf(error, "Could not change language. The font file is corrupted!");
				}
			}
			else
			{
				sprintf(error, "Could not change language. Not enough memory!");
			}
		}
error:
		WiiSettings.language = WiiSettings.language;
		if(WiiSettings.language == LANG_KOREAN || WiiSettings.language == LANG_JAPANESE)
			WiiSettings.language = LANG_ENGLISH;
	}

	if(currentFont != FONT_DEFAULT)
	{
		SuspendGui();
		DeinitFreeType();
		if(ext_font_ttf) mem2_free(ext_font_ttf, MEM2_EXTFONT);
		ext_font_ttf = NULL;
		InitFreeType((u8*)font_ttf, font_ttf_size);
		currentFont = FONT_DEFAULT;
		ResetText();
		ResumeGui();

		if(error[0] != 0)
			ErrorPrompt(error);
	}
	else
	{
		SuspendGui();
		ResetText();
		ResumeGui();
	}
}

void ChangeTheme()
{
	if(curTheme[1] == 0)
		return;

	SuspendGui();
#if 1
	if(strcmp(curTheme, "random") == 0 || strcmp(curTheme, "dynamic") == 0)
	{
		int val = rand() % 4 + 1;
		if(isRepeat == val) {
			++val;
			if(val > 4)
				val -= 2;
			//printf("give me info: repeated");
		}
		
		isRepeat = val;
		switch(val) {
			case 1: sprintf(curTheme, "%s", "gray"); break;
			case 2: sprintf(curTheme, "%s", "red"); break;
			case 3: sprintf(curTheme, "%s", "green"); break;
			case 4: sprintf(curTheme, "%s", "blue"); break;
			//case 5: sprintf(curTheme, "%s", "blank"); break;
		}
	}
	
	if(strcmp(curTheme, "blue") == 0)
	{
		bg->SetImage(bg_blue_jpg, bg_blue_jpg_size);
		navDivider->SetImage(nav_divider_blue_png);
		btnBottom->SetImage(button_bottom_blue_png);
		btnBottomOver->SetImage(button_bottom_over_blue_png);
		arrowRightSmall->SetImage(arrow_right_small_blue_png);
	}
	else if(strcmp(curTheme, "green") == 0)
	{
		bg->SetImage(bg_green_jpg, bg_green_jpg_size);
		navDivider->SetImage(nav_divider_green_png);
		btnBottom->SetImage(button_bottom_green_png);
		btnBottomOver->SetImage(button_bottom_over_green_png);
		arrowRightSmall->SetImage(arrow_right_small_green_png);
	}
	else if(strcmp(curTheme, "red") == 0)
	{
		bg->SetImage(bg_red_jpg, bg_red_jpg_size);
		navDivider->SetImage(nav_divider_red_png);
		btnBottom->SetImage(button_bottom_red_png);
		btnBottomOver->SetImage(button_bottom_over_red_png);
		arrowRightSmall->SetImage(arrow_right_small_red_png);
	}
	else if(strcmp(curTheme, "gray") == 0) //for dynamic option
	{
		bg->SetImage(bg_jpg, bg_jpg_size);
		navDivider->SetImage(nav_divider_png);
		btnBottom->SetImage(button_bottom_png);
		btnBottomOver->SetImage(button_bottom_over_png);
		arrowRightSmall->SetImage(arrow_right_small_png);
	}
	else if(strcmp(curTheme, "blank") == 0)
	{
		bgImg->SetAlpha(0);
	}
#endif
	ResumeGui();
}

/****************************************************************************
 * WindowPrompt
 *
 * Displays a prompt window to user, with information, an error message, or
 * presenting a user with a choice
 ***************************************************************************/
int
WindowPrompt(const char *title, wchar_t *msg, const char *btn1Label, const char *btn2Label)
{
	if(!mainWindow || ExitRequested)
		return 0;

	int choice = -1;

	GuiWindow promptWindow(556,244);
	promptWindow.SetAlignment(ALIGN_CENTRE, ALIGN_MIDDLE);
	promptWindow.SetPosition(0, -10);
	GuiImageData btnOutline(button_png);
	GuiImageData btnOutlineOver(button_over_png);

	GuiImageData dialogBox(dialogue_box_png);
	GuiImage dialogBoxImg(&dialogBox);
	dialogBoxImg.SetAlpha(220);

	GuiText titleTxt(title, 28, (GXColor){255, 255, 255, 255});
	titleTxt.SetAlignment(ALIGN_CENTRE, ALIGN_TOP);
	titleTxt.SetPosition(0,18);
	GuiText msgTxt(NULL, 20, (GXColor){255, 255, 255, 255});
	msgTxt.SetWText(msg);
	msgTxt.SetAlignment(ALIGN_CENTRE, ALIGN_MIDDLE);
	msgTxt.SetPosition(0,-20);
	msgTxt.SetWrap(true, 430);

	GuiText btn1Txt(btn1Label, 20, (GXColor){255, 255, 255, 255});
	GuiImage btn1Img(&btnOutline);
	GuiImage btn1ImgOver(&btnOutlineOver);
	GuiButton btn1(btnOutline.GetWidth(), btnOutline.GetHeight());

	if(btn2Label)
	{
		btn1.SetAlignment(ALIGN_LEFT, ALIGN_BOTTOM);
		btn1.SetPosition(20, -40);
	}
	else
	{
		btn1.SetAlignment(ALIGN_CENTRE, ALIGN_BOTTOM);
		btn1.SetPosition(0, -40);
	}

	btn1.SetLabel(&btn1Txt);
	btn1.SetImage(&btn1Img);
	btn1.SetImageOver(&btn1ImgOver);
	btn1.SetTrigger(trigA);
	btn1.SetSelectable(false);
	btn1.SetEffectGrow();

	GuiText btn2Txt(btn2Label, 20, (GXColor){255, 255, 255, 255});
	GuiImage btn2Img(&btnOutline);
	GuiImage btn2ImgOver(&btnOutlineOver);
	GuiButton btn2(btnOutline.GetWidth(), btnOutline.GetHeight());
	btn2.SetAlignment(ALIGN_RIGHT, ALIGN_BOTTOM);
	btn2.SetPosition(-20, -40);
	btn2.SetLabel(&btn2Txt);
	btn2.SetImage(&btn2Img);
	btn2.SetImageOver(&btn2ImgOver);
	btn2.SetTrigger(trigA);
	btn2.SetSelectable(false);
	btn2.SetEffectGrow();

	promptWindow.Append(&dialogBoxImg);
	promptWindow.Append(&titleTxt);
	promptWindow.Append(&msgTxt);
	promptWindow.Append(&btn1);

	if(btn2Label)
		promptWindow.Append(&btn2);

	promptWindow.SetEffect(EFFECT_FADE, 50);
	CancelAction();

	bool isDisabled = mainWindow->Find(disabled);

	SuspendGui();
	mainWindow->SetState(STATE_DISABLED);
	if(!isDisabled)
		mainWindow->Append(disabled);
	mainWindow->Append(&promptWindow);
	ResumeGui();

	while(choice == -1)
	{
		usleep(THREAD_SLEEP);

		if(btn1.GetState() == STATE_CLICKED || userInput[0].pad.btns_d == PAD_BUTTON_A ||
				userInput[0].cpad.data.down == CTR_BUTTON_A)
			choice = 1;
		else if(btn2.GetState() == STATE_CLICKED || userInput[0].pad.btns_d == PAD_BUTTON_B ||
				userInput[0].cpad.data.down == CTR_BUTTON_B ||
				userInput[0].wpad->btns_d & WPAD_CLASSIC_BUTTON_B) // Because Wii U Pro Controller...
			choice = 0;

		if(guiShutdown)
			choice = 0;
	}

	promptWindow.SetEffect(EFFECT_FADE, -50);
	while(promptWindow.GetEffect() > 0 && !guiShutdown) usleep(THREAD_SLEEP);
	SuspendGui();
	mainWindow->Remove(&promptWindow);
	if(!isDisabled)
		mainWindow->Remove(disabled);
	mainWindow->SetState(STATE_DEFAULT);
	ResumeGui();
	return choice;
}

int WindowPrompt(const char *title, const char *msg, const char *btn1Label, const char *btn2Label)
{
	wchar_t *tempmsg = charToWideChar(gettext(msg));
	int res = WindowPrompt(title, tempmsg, btn1Label, btn2Label);
	delete[] tempmsg;
	return res;
}

/****************************************************************************
 * ProgressWindow
 *
 * Opens a window, which displays progress to the user. Can either display a
 * progress bar showing % completion, or a throbber that only shows that an
 * action is in progress.
 ***************************************************************************/
static int progsleep = 0;
static UpdateCallback progressCancelCallback = NULL;

static void
ProgressWindow(char *title, char *msg)
{
	GuiWindow promptWindow(556,244);
	promptWindow.SetAlignment(ALIGN_CENTRE, ALIGN_MIDDLE);
	promptWindow.SetPosition(0, -10);
	GuiImageData btnOutline(button_png);
	GuiImageData btnOutlineOver(button_over_png);

	GuiImageData dialogBox(dialogue_box_png);
	GuiImage dialogBoxImg(&dialogBox);
	dialogBoxImg.SetAlpha(220);
	
	int baroffset = 556/2 - progressEmpty->GetWidth()/2;

	GuiImage progressEmptyImg(progressEmpty);
	progressEmptyImg.SetAlignment(ALIGN_LEFT, ALIGN_MIDDLE);
	progressEmptyImg.SetPosition(baroffset, 40);
	
	GuiImage progressLeftImg(progressLeft);
	progressLeftImg.SetAlignment(ALIGN_LEFT, ALIGN_MIDDLE);
	progressLeftImg.SetPosition(baroffset, 40);
	progressLeftImg.SetVisible(false);
	
	GuiImage progressMidImg(progressMid);
	progressMidImg.SetAlignment(ALIGN_LEFT, ALIGN_MIDDLE);
	progressMidImg.SetPosition(baroffset+8, 40);
	progressMidImg.SetTile(0);

	GuiImage progressLineImg(progressLine);
	progressLineImg.SetAlignment(ALIGN_LEFT, ALIGN_MIDDLE);
	progressLineImg.SetPosition(baroffset+8, 40);
	progressLineImg.SetVisible(false);

	GuiImage progressRightImg(progressRight);
	progressRightImg.SetAlignment(ALIGN_RIGHT, ALIGN_MIDDLE);
	progressRightImg.SetPosition(-baroffset, 40);
	progressRightImg.SetVisible(false);

	GuiImage throbberImg(throbber);
	throbberImg.SetAlignment(ALIGN_CENTRE, ALIGN_MIDDLE);
	throbberImg.SetPosition(0, 40);

	GuiText titleTxt(title, 28, (GXColor){255, 255, 255, 255});
	titleTxt.SetAlignment(ALIGN_CENTRE, ALIGN_TOP);
	titleTxt.SetPosition(0,18);
	GuiText msgTxt(msg, 20, (GXColor){255, 255, 255, 255});
	msgTxt.SetAlignment(ALIGN_CENTRE, ALIGN_TOP);
	msgTxt.SetPosition(0, 80);

	GuiText cancelBtnTxt("Cancel", 20, (GXColor){255, 255, 255, 255});
	GuiImage cancelBtnImg(&btnOutline);
	GuiImage cancelBtnImgOver(&btnOutlineOver);
	GuiButton cancelBtn(btnOutline.GetWidth(), btnOutline.GetHeight());

	cancelBtn.SetAlignment(ALIGN_CENTRE, ALIGN_BOTTOM);
	cancelBtn.SetPosition(0, -20);
	cancelBtn.SetLabel(&cancelBtnTxt);
	cancelBtn.SetImage(&cancelBtnImg);
	cancelBtn.SetImageOver(&cancelBtnImgOver);
	cancelBtn.SetTrigger(trigA);
	cancelBtn.SetSelectable(false);
	cancelBtn.SetEffectGrow();
	cancelBtn.SetUpdateCallback(progressCancelCallback);
	
	promptWindow.Append(&dialogBoxImg);
	promptWindow.Append(&titleTxt);
	promptWindow.Append(&msgTxt);
	
	if(progressCancelCallback)
	{
		msgTxt.SetPosition(0, 60);
		throbberImg.SetPosition(0, 10);
		promptWindow.Append(&cancelBtn);
	}

	if(showProgress == 1)
	{
		promptWindow.Append(&progressEmptyImg);
		promptWindow.Append(&progressLeftImg);
		promptWindow.Append(&progressMidImg);
		promptWindow.Append(&progressLineImg);
		promptWindow.Append(&progressRightImg);
	}
	else
	{
		promptWindow.Append(&throbberImg);
	}
	
	// wait to see if progress flag changes soon
	progsleep = 400000;

	while(progsleep > 0)
	{
		if(!showProgress)
			break;
		usleep(THREAD_SLEEP);
		progsleep -= THREAD_SLEEP;
	}

	if(!showProgress || progressThreadHalt > 0)
		return;

	SuspendGui();
	int oldState = mainWindow->GetState();
	bool isDisabled = mainWindow->Find(disabled);
	mainWindow->SetState(STATE_DISABLED);
	if(!isDisabled)
		mainWindow->Append(disabled);
	mainWindow->Append(&promptWindow);
	ResumeGui();

	float angle = 0;
	u32 count = 0;
	float done = 0;
	int tile = 0;
	int maxtile = (progressEmpty->GetWidth()-16)/4;

	while(showProgress && progressThreadHalt == 0)
	{
		progsleep = 20000;

		while(progsleep > 0)
		{
			if(!showProgress)
				break;
			usleep(THREAD_SLEEP);
			progsleep -= THREAD_SLEEP;
		}
		
		if(ssTimer != 0) //avoind the screensaver, it causes weird glitches
		{
			ssTimer = 0;
			screensaverThreadHalt = 1;
		}

		static char lastProgMsg[200] = {0};
		if(progressMsg[0] && strcmp(lastProgMsg, progressMsg) != 0)
		{
			strncpy(lastProgMsg, progressMsg, sizeof(lastProgMsg)-1);
			lastProgMsg[sizeof(lastProgMsg)-1] = 0;
			msgTxt.SetText(progressMsg);
		}

		if(showProgress == 1)
		{
			done = progressDone/(float)progressTotal;
			if(done > 0.02)
			{
				progressLeftImg.SetVisible(true);
				tile = (maxtile+2)*(done-0.02);
				if(tile > maxtile) tile = maxtile;
				progressMidImg.SetTile(tile);
				progressLineImg.SetPosition(baroffset+8 + tile*4, 40);
				progressLineImg.SetVisible(true);
			}
			
			if(tile == maxtile)
			{
				progressLineImg.SetVisible(false);
				progressRightImg.SetVisible(true);
			}
		}
		else if(showProgress == 2)
		{
			if(count % 5 == 0)
			{
				angle+=45.0f;
				if(angle >= 360.0f)
					angle = 0;
				throbberImg.SetAngle(angle);
			}
			++count;
		}
	}

	SuspendGui();
	mainWindow->Remove(&promptWindow);
	if(!isDisabled)
		mainWindow->Remove(disabled);
	mainWindow->SetState(oldState);
	ResumeGui();
}

static void *ProgressThread (void *arg)
{
	while(1)
	{
		if(progressThreadHalt == 1)
			LWP_SuspendThread (progressthread);
		if(progressThreadHalt == 2)
			return NULL;

		ProgressWindow(progressTitle, progressMsg);
		usleep(THREAD_SLEEP);
	}
	return NULL;
}

/****************************************************************************
 * CancelAction
 *
 * Signals the GUI progress window thread to halt, and waits for it to
 * finish. Prevents multiple progress window events from interfering /
 * overriding each other.
 ***************************************************************************/
void
CancelAction()
{
	progressThreadHalt = 1;
	showProgress = 0;
	progressCancelCallback = NULL;

	if(progressthread == LWP_THREAD_NULL)
		return;

	// wait for thread to finish
	while(!LWP_ThreadIsSuspended(progressthread))
		usleep(THREAD_SLEEP);
}

/****************************************************************************
 * ShowProgress
 *
 * Updates the variables used by the progress window for drawing a progress
 * bar. Also resumes the progress window thread if it is suspended.
 ***************************************************************************/
extern "C" {
void
ShowProgress (const char *msg, int done, int total)
{
	if(progressthread == LWP_THREAD_NULL || guiShutdown)
		return;

	if(!mainWindow || ExitRequested)
		return;

	if(total <= 0 || done < 0) // invalid values
		return;

	if(done > total) // this shouldn't happen
		done = total;

	if(showProgress != 1)
		CancelAction(); // wait for previous progress window to finish

	snprintf(progressMsg, 200, "%s", gettext(msg));
	sprintf(progressTitle, "Please Wait");
	progressThreadHalt = 0;
	showProgress = 1;
	progressTotal = total;
	progressDone = done;

	LWP_ResumeThread (progressthread);
}
}
/****************************************************************************
 * ShowAction
 *
 * Shows that an action is underway. Also resumes the progress window thread
 * if it is suspended.
 ***************************************************************************/
void
ShowAction (const char *msg, UpdateCallback cancelCallback)
{
	if(!mainWindow || ExitRequested)
		return;

	if(progressthread == LWP_THREAD_NULL || guiShutdown)
		return;

	if(showProgress != 2)
		CancelAction(); // wait for previous progress window to finish

	// Reduce the loop times for ADX/BRSTM/etc to 0 so that other files load freely
	wiiSpecialLoops(0);
	//loop_ed_point = 0;
	
	snprintf(progressMsg, 200, "%s", gettext(msg));
	sprintf(progressTitle, "Please Wait");
	progressThreadHalt = 0;
	showProgress = 2;
	progressDone = 0;
	progressTotal = 0;
	progressCancelCallback = cancelCallback;
		
	LWP_ResumeThread (progressthread);
}

void
ShowAction (const char *msg)
{
	ShowAction (msg, NULL);
}

void ErrorPrompt(const char *msg)
{
	WindowPrompt("Error", gettext(msg), "OK", NULL);
}

int ErrorPromptRetry(const char *msg)
{
	return WindowPrompt("Error", gettext(msg), "Retry", "Cancel");
}

void ErrorPrompt(wchar_t *msg)
{
	WindowPrompt("Error", msg, "OK", NULL);
}

int ErrorPromptRetry(wchar_t *msg)
{
	return WindowPrompt("Error", msg, "Retry", "Cancel");
}

void InfoPrompt(const char *msg)
{
	WindowPrompt("Information", gettext(msg), "OK", NULL);
}

void InfoPrompt(const char *title, const char *msg)
{
	WindowPrompt(title, gettext(msg), "OK", NULL);
}

void InfoPrompt(wchar_t *msg)
{
	WindowPrompt("Information", msg, "OK", NULL);
}

void InfoPrompt(const char *title, wchar_t *msg)
{
	WindowPrompt(title, msg, "OK", NULL);
}

/****************************************************************************
 * OnScreenKeyboard
 *
 * Opens an on-screen keyboard window, with the data entered being stored
 * into the specified variable.
 ***************************************************************************/
bool OnScreenKeyboard(char *var, u32 maxlen)
{
	int save = -1;

	GuiKeyboard keyboard(var, maxlen);

	GuiImageData btnOutline(button_png);
	GuiImageData btnOutlineOver(button_over_png);

	GuiText okBtnTxt("OK", 20, (GXColor){255, 255, 255, 255});
	GuiImage okBtnImg(&btnOutline);
	GuiImage okBtnImgOver(&btnOutlineOver);
	GuiButton okBtn(btnOutline.GetWidth(), btnOutline.GetHeight());

	okBtn.SetAlignment(ALIGN_LEFT, ALIGN_BOTTOM);
	okBtn.SetPosition(25, -25);

	okBtn.SetLabel(&okBtnTxt);
	okBtn.SetImage(&okBtnImg);
	okBtn.SetImageOver(&okBtnImgOver);
	okBtn.SetTrigger(trigA);
	okBtn.SetEffectGrow();

	GuiText cancelBtnTxt("Cancel", 20, (GXColor){255, 255, 255, 255});
	GuiImage cancelBtnImg(&btnOutline);
	GuiImage cancelBtnImgOver(&btnOutlineOver);
	GuiButton cancelBtn(btnOutline.GetWidth(), btnOutline.GetHeight());
	cancelBtn.SetAlignment(ALIGN_RIGHT, ALIGN_BOTTOM);
	cancelBtn.SetPosition(-25, -25);
	cancelBtn.SetLabel(&cancelBtnTxt);
	cancelBtn.SetImage(&cancelBtnImg);
	cancelBtn.SetImageOver(&cancelBtnImgOver);
	cancelBtn.SetTrigger(trigA);
	cancelBtn.SetEffectGrow();

	keyboard.Append(&okBtn);
	keyboard.Append(&cancelBtn);

	SuspendGui();
	mainWindow->SetState(STATE_DISABLED);
	mainWindow->Append(disabled);
	mainWindow->Append(&keyboard);
	ResumeGui();

	while(save == -1)
	{
		usleep(THREAD_SLEEP);

		/* Real Wii USB keyboard typing support */
		keyboard_event ke;
		while(KEYBOARD_GetEvent(&ke) > 0)
		{
			if(ke.type != KEYBOARD_PRESSED) continue;
			u16 sym = ke.symbol;
			size_t cur = strlen(keyboard.kbtextstr);
			if(sym == KS_Return || sym == '\r' || sym == '\n')
			{ save = 1; break; }
			else if(sym == KS_Escape || sym == 0x1B)
			{ save = 0; break; }
			else if(sym == KS_BackSpace || sym == 0x08 || sym == 0x7F)
			{
				if(cur > 0) { keyboard.kbtextstr[cur - 1] = 0; keyboard.RefreshKbText(); }
			}
			else if(sym >= 0x20 && sym <= 0x7E && cur < maxlen && cur + 1 < sizeof(keyboard.kbtextstr))
			{
				keyboard.kbtextstr[cur] = (char)sym;
				keyboard.kbtextstr[cur + 1] = 0;
				keyboard.RefreshKbText();
			}
		}
		if(save != -1) break;

		if(okBtn.GetState() == STATE_CLICKED)
			save = 1;
		else if(cancelBtn.GetState() == STATE_CLICKED || userInput[0].pad.btns_d == PAD_BUTTON_B ||
				userInput[0].cpad.data.down & CTR_BUTTON_B ||
				userInput[0].wpad->btns_d & WPAD_CLASSIC_BUTTON_B) // Wii U Pro Controller
			save = 0;
	}

	if(save)
		snprintf(var, maxlen+1, "%s", keyboard.kbtextstr);

	SuspendGui();
	mainWindow->Remove(&keyboard);
	mainWindow->Remove(disabled);
	mainWindow->SetState(STATE_DEFAULT);
	ResumeGui();

	return save;
}

bool OnScreenKeypad(char *var, u32 maxlen, bool enableNegative = false)
{
	int save = -1;

	GuiKeypad keypad(var, maxlen);
	
	if(enableNegative)
		keypad.EnableNegative();

	GuiImageData btnOutline(button_png);
	GuiImageData btnOutlineOver(button_over_png);

	GuiText okBtnTxt("OK", 20, (GXColor){255, 255, 255, 255});
	GuiImage okBtnImg(&btnOutline);
	GuiImage okBtnImgOver(&btnOutlineOver);
	GuiButton okBtn(btnOutline.GetWidth(), btnOutline.GetHeight());

	okBtn.SetAlignment(ALIGN_LEFT, ALIGN_BOTTOM);
	okBtn.SetPosition(25, -25);

	okBtn.SetLabel(&okBtnTxt);
	okBtn.SetImage(&okBtnImg);
	okBtn.SetImageOver(&okBtnImgOver);
	okBtn.SetTrigger(trigA);
	okBtn.SetEffectGrow();

	GuiText cancelBtnTxt("Cancel", 20, (GXColor){255, 255, 255, 255});
	GuiImage cancelBtnImg(&btnOutline);
	GuiImage cancelBtnImgOver(&btnOutlineOver);
	GuiButton cancelBtn(btnOutline.GetWidth(), btnOutline.GetHeight());
	cancelBtn.SetAlignment(ALIGN_RIGHT, ALIGN_BOTTOM);
	cancelBtn.SetPosition(-25, -25);
	cancelBtn.SetLabel(&cancelBtnTxt);
	cancelBtn.SetImage(&cancelBtnImg);
	cancelBtn.SetImageOver(&cancelBtnImgOver);
	cancelBtn.SetTrigger(trigA);
	cancelBtn.SetEffectGrow();

	keypad.Append(&okBtn);
	keypad.Append(&cancelBtn);

	SuspendGui();
	mainWindow->SetState(STATE_DISABLED);
	mainWindow->Append(disabled);
	mainWindow->Append(&keypad);
	ResumeGui();

	while(save == -1)
	{
		usleep(THREAD_SLEEP);

		if(okBtn.GetState() == STATE_CLICKED)
			save = 1;
		else if(cancelBtn.GetState() == STATE_CLICKED)
			save = 0;
	}

	if(save)
		snprintf(var, maxlen+1, "%s", keypad.kptextstr);

	SuspendGui();
	mainWindow->Remove(&keypad);
	mainWindow->Remove(disabled);
	mainWindow->SetState(STATE_DEFAULT);
	ResumeGui();

	return save;
}

/****************************************************************************
 * SettingWindow
 *
 * Opens a new window, with the specified window element appended. Allows
 * for a customizable prompted setting.
 ***************************************************************************/
static int
SettingWindow(const char *title, GuiWindow *w)
{
	int save = -1;

	GuiWindow promptWindow(556,244);
	promptWindow.SetAlignment(ALIGN_CENTRE, ALIGN_MIDDLE);
	GuiImageData btnOutline(button_png);
	GuiImageData btnOutlineOver(button_over_png);

	GuiImageData dialogBox(dialogue_box_png);
	GuiImage dialogBoxImg(&dialogBox);
	dialogBoxImg.SetAlpha(220);

	GuiText titleTxt(title, 28, (GXColor){255, 255, 255, 255});
	titleTxt.SetAlignment(ALIGN_CENTRE, ALIGN_TOP);
	titleTxt.SetPosition(0,18);

	GuiText okBtnTxt("OK", 20, (GXColor){255, 255, 255, 255});
	GuiImage okBtnImg(&btnOutline);
	GuiImage okBtnImgOver(&btnOutlineOver);
	GuiButton okBtn(btnOutline.GetWidth(), btnOutline.GetHeight());

	okBtn.SetAlignment(ALIGN_LEFT, ALIGN_BOTTOM);
	okBtn.SetPosition(20, -25);

	okBtn.SetLabel(&okBtnTxt);
	okBtn.SetImage(&okBtnImg);
	okBtn.SetImageOver(&okBtnImgOver);
	okBtn.SetTrigger(trigA);
	okBtn.SetSelectable(false);
	okBtn.SetEffectGrow();

	GuiText cancelBtnTxt("Cancel", 20, (GXColor){255, 255, 255, 255});
	GuiImage cancelBtnImg(&btnOutline);
	GuiImage cancelBtnImgOver(&btnOutlineOver);
	GuiButton cancelBtn(btnOutline.GetWidth(), btnOutline.GetHeight());
	cancelBtn.SetAlignment(ALIGN_RIGHT, ALIGN_BOTTOM);
	cancelBtn.SetPosition(-20, -25);
	cancelBtn.SetLabel(&cancelBtnTxt);
	cancelBtn.SetImage(&cancelBtnImg);
	cancelBtn.SetImageOver(&cancelBtnImgOver);
	cancelBtn.SetTrigger(trigA);
	cancelBtn.SetSelectable(false);
	cancelBtn.SetEffectGrow();

	promptWindow.Append(&dialogBoxImg);
	promptWindow.Append(&titleTxt);
	promptWindow.Append(&okBtn);
	promptWindow.Append(&cancelBtn);

	SuspendGui();
	mainWindow->SetState(STATE_DISABLED);
	mainWindow->Append(disabled);
	mainWindow->Append(&promptWindow);
	mainWindow->Append(w);
	ResumeGui();

	while(save == -1)
	{
		usleep(THREAD_SLEEP);

		if(okBtn.GetState() == STATE_CLICKED)
			save = 1;
		else if(cancelBtn.GetState() == STATE_CLICKED)
			save = 0;
		
		else if(userInput[0].pad.btns_d == PAD_BUTTON_A ||
				userInput[0].cpad.data.down == CTR_BUTTON_A)
			save = 1;
		else if(userInput[0].pad.btns_d == PAD_BUTTON_B ||
				userInput[0].cpad.data.down == CTR_BUTTON_B ||
				userInput[0].wpad->btns_d & WPAD_CLASSIC_BUTTON_B)
			save = 0;
	}
	SuspendGui();
	mainWindow->Remove(&promptWindow);
	mainWindow->Remove(w);
	mainWindow->Remove(disabled);
	mainWindow->SetState(STATE_DEFAULT);
	ResumeGui();
	return save;
}

/****************************************************************************
 * CreditsWindow
 * Display credits, legal copyright and licence
 *
 * THIS MUST NOT BE REMOVED OR DISABLED IN ANY DERIVATIVE WORK
 ***************************************************************************/

//int debug_mem = 0;
char name[] = "Diego A.";

//static vu32* SIPOLL = (vu32*)0xCC006430;

/*int lp0 = 0;
int lp1 = 0;
int lp2 = 0;
int lp3 = 0;
*/

// these are used in cache2.c, move 'em, and name them better geez
int getWeird = 0;
//int getMESS = 0;
int cntReconnect = 0;

static void CreditsWindow()
{
	int i = 0;
	int y = 76;

	GuiWindow *oldWindow = mainWindow;
	GuiWindow creditsWindow(screenwidth, screenheight);

	creditsWindow.Append(bgImg);

	GuiImage logoImg(logo);
	logoImg.SetAlignment(ALIGN_CENTRE, ALIGN_TOP);
	logoImg.SetPosition(0, 30);

	creditsWindow.Append(&logoImg);

	GuiWindow alignWindow(0, screenheight);
	alignWindow.SetAlignment(ALIGN_CENTRE, ALIGN_TOP);
	creditsWindow.Append(&alignWindow);

	int numEntries = 14;
	GuiText *txt[numEntries];

	wchar_t appVersion[20];
	swprintf(appVersion, 20, L"%s %s", gettext("Version"), APPVERSION);

	char iosVersion[30];

	sprintf(iosVersion, "IOS: %d", IOS_GetVersion());

	txt[i] = new GuiText(NULL, 16, (GXColor){255, 255, 255, 255});
	txt[i]->SetWText(appVersion);
	txt[i]->SetAlignment(ALIGN_RIGHT, ALIGN_TOP);
	txt[i]->SetPosition((screenwidth/2)-45,30); i++;

	txt[i] = new GuiText(iosVersion, 16, (GXColor){255, 255, 255, 255});
	txt[i]->SetAlignment(ALIGN_RIGHT, ALIGN_TOP);
	txt[i]->SetPosition((screenwidth/2)-45,56); i++;

	txt[i] = new GuiText(" ", 16, (GXColor){255, 255, 255, 255});
	txt[i]->SetAlignment(ALIGN_CENTRE, ALIGN_TOP);
	txt[i]->SetPosition(0,y); i++; y+=44;

	txt[i] = new GuiText("Wii Tube", 24, (GXColor){255, 255, 255, 255});
	txt[i]->SetAlignment(ALIGN_CENTRE, ALIGN_TOP);
	txt[i]->SetPosition(0,y); i++; y+=34;

	txt[i] = new GuiText("YouTube TV-inspired player for Nintendo Wii", 16, (GXColor){170, 170, 170, 255});
	txt[i]->SetAlignment(ALIGN_CENTRE, ALIGN_TOP);
	txt[i]->SetPosition(0,y); i++; y+=36;

	txt[i] = new GuiText("Wii Tube Author", 20, (GXColor){160, 160, 160, 255});
	txt[i]->SetAlignment(ALIGN_RIGHT, ALIGN_TOP);
	txt[i]->SetPosition(-15,y); i++;
	txt[i] = new GuiText("aidaninvents", 20, (GXColor){255, 255, 255, 255});
	txt[i]->SetAlignment(ALIGN_LEFT, ALIGN_TOP);
	txt[i]->SetPosition(15,y); i++; y+=32;

	txt[i] = new GuiText("Forked off of", 18, (GXColor){160, 160, 160, 255});
	txt[i]->SetAlignment(ALIGN_RIGHT, ALIGN_TOP);
	txt[i]->SetPosition(-15,y); i++;
	txt[i] = new GuiText("WiiMC-SS / WiiMC", 18, (GXColor){255, 255, 255, 255});
	txt[i]->SetAlignment(ALIGN_LEFT, ALIGN_TOP);
	txt[i]->SetPosition(15,y); i++; y+=36;

	txt[i] = new GuiText("Engine Credits", 16, (GXColor){160, 160, 160, 255});
	txt[i]->SetAlignment(ALIGN_CENTRE, ALIGN_TOP);
	txt[i]->SetPosition(0,y); i++; y+=24;

	txt[i] = new GuiText("Tantric | rodries | Extrems | Diego A. | FFmpeg", 14, (GXColor){220, 220, 220, 255});
	txt[i]->SetAlignment(ALIGN_CENTRE, ALIGN_TOP);
	txt[i]->SetPosition(0,y); i++; y+=22;

	txt[i] = new GuiText("Artwork: Sam Mularczyk | Original Logo: Psyche & drmr", 13, (GXColor){160, 160, 160, 255});
	txt[i]->SetAlignment(ALIGN_CENTRE, ALIGN_TOP);
	txt[i]->SetPosition(0,y); i++; y+=26;

	txt[i] = new GuiText("Thanks to: Yuji Naka | Makoto Raiku | BearSSL | libogc", 13, (GXColor){160, 160, 160, 255});
	txt[i]->SetAlignment(ALIGN_CENTRE, ALIGN_TOP);
	txt[i]->SetPosition(0,y); i++; y+=36;

	txt[i] = new GuiText("github.com/aidaninvents/WiiTube", 14, (GXColor){170, 170, 170, 255});
	txt[i]->SetAlignment(ALIGN_CENTRE, ALIGN_TOP);
	txt[i]->SetPosition(0,y);
	txt[i]->SetWrap(true, 500);

	for(i=0; i < numEntries; i++)
		alignWindow.Append(txt[i]);

	GuiText backBtnTxt("Go back", 18, (GXColor){255, 255, 255, 255});
	backBtnTxt.SetAlignment(ALIGN_CENTRE, ALIGN_TOP);
	backBtnTxt.SetPosition(-6, 10);
	GuiImage backBtnImg(btnBottom);
	GuiImage backBtnImgOver(btnBottomOver);
	if(screenwidth > 640) {
		backBtnImg.SetScaleX(1.112f);
		backBtnImgOver.SetScaleX(1.112f);
	}
	GuiImage backBtnArrow(arrowRightSmall);
	backBtnArrow.SetAlignment(ALIGN_CENTRE, ALIGN_TOP);
	backBtnArrow.SetPosition(backBtnTxt.GetTextWidth()/2 + 6, 11);
	GuiButton backBtn(screenwidth, btnBottom->GetHeight());
	backBtn.SetAlignment(ALIGN_LEFT, ALIGN_BOTTOM);
	backBtn.SetPosition(0, 0);
	backBtn.SetLabel(&backBtnTxt);
	backBtn.SetImage(&backBtnImg);
	backBtn.SetImageOver(&backBtnImgOver);
	backBtn.SetIcon(&backBtnArrow);
	backBtn.SetTrigger(trigA);
	backBtn.SetTrigger(trigB);

	creditsWindow.Append(&backBtn);

	SuspendGui();
	mainWindow = &creditsWindow;
	ResumeGui();

	while(creditsThreadHalt == 0)
	{
		usleep(THREAD_SLEEP);
		
		if(backBtn.GetState() == STATE_CLICKED)
			break;
	}

	SuspendGui();
	creditsWindow.RemoveAll();
	alignWindow.RemoveAll();
	for(i=0; i < numEntries; i++)
	{
		if(txt[i]) { delete txt[i]; txt[i] = NULL; }
	}
	mainWindow = oldWindow;
	ResumeGui();

	if(isDynamic) {
		sprintf(curTheme, "%s", "dynamic");
		ChangeTheme();
	}

/*	FILE* fp = fopen("sd1:/REGS_VI.bin", "wb");
	fwrite((void*)0xCC002000, 1, 0x40, fp);
	fclose(fp); */
}

static void *CreditsThread(void *arg)
{
	while(1)
	{
		LWP_SuspendThread (creditsthread);

		if(creditsThreadHalt == 2)
			break;

		CreditsWindow();
		usleep(THREAD_SLEEP);
	}
	return NULL;
}

static void ResumeCreditsThread()
{
	if(creditsthread == LWP_THREAD_NULL || guiShutdown)
		return;

	creditsThreadHalt = 0;
	LWP_ResumeThread(creditsthread);
}

static void DisplayCredits(void *ptr)
{
	if(logoBtn->GetState() != STATE_CLICKED)
		return;

	logoBtn->ResetState();
	ResumeCreditsThread();
}

static void UpdateAudiobarModeBtn()
{
	switch(WiiSettings.playOrder)
	{
		case PLAY_SINGLE:
			audiobarModeImg->SetImage(actionbarSingle);
			audiobarModeTip->SetText("Single Play");
			break;
		case PLAY_CONTINUOUS:
			audiobarModeImg->SetImage(actionbarContinuous);
			audiobarModeTip->SetText("Continuous Play");
			break;
		case PLAY_SHUFFLE:
			audiobarModeImg->SetImage(actionbarShuffle);
			audiobarModeTip->SetText("Shuffle");
			break;
		case PLAY_LOOP:
			audiobarModeImg->SetImage(actionbarLoop);
			audiobarModeTip->SetText("Loop");
			break;
		case PLAY_THROUGH:
			audiobarModeImg->SetImage(actionbarThrough);
			audiobarModeTip->SetText("Through");
			break;
	}
}

void DisableVideoImg()
{
	if(!videoImg)
		return;

	videoImg->SetVisible(false);
}

void EnableVideoImg()
{
	if(!videoImg)
		return;

	// Tiled rendering messes up screenshot
	//bgImg->SetAlpha(WiiSettings.tiledRender ? 255 : 200);

	videoImg->SetScaleY(screenheight/(float)vmode->efbHeight);
	videoImg->SetVisible(true);
}

bool VideoImgVisible()
{
	if(!videoImg)
		return false;

	return videoImg->IsVisible();
}

u16 numarray[8192];
static bool shuffleOnce = true;
unsigned get_inf = time(0);

static bool BNRonce = true;

//Shuffle ss banners, stackoverflow.com

void ShuffleBanners()
{
	//if(WiiSettings.bannerLimit == 1)
		//return;
	
	WiiSettings.bannerLimit = ParseJPEG();

	int low = 0;
	int	high = WiiSettings.bannerLimit-1;

    int arraylength = high - low + 1; //not sure why, but it's including 0 so the 2 fixes that.
    //numarray[arraylength];

    /* Create array from low and high numbers provided. */
    int i;
    int j = low;
    for (i = 0; i < arraylength; i++)
    {
       numarray[i] = j + i;
     //  printf("%d\t", numarray[i]);
    }

    /* Shuffle array. */
    int temp;
    int randindex;
    for (i = 0; i < arraylength; i++)
    {
        temp = numarray[i];
        randindex = rand_r(&get_inf) % arraylength;
        if (numarray[i] == numarray[randindex])
        {
            i = i - 1;
        }
        else
        {
            numarray[i] = numarray[randindex];
            numarray[randindex] = temp;
        }
    }
}

/****************************************************************************
 * MenuBrowse
 ***************************************************************************/

static BROWSERENTRY *thumbIndex = NULL;
//static bool thumbLoad = false;
int embedded_pic = 0;

char locate_paths[1024] = { 0 };
char actual_path[1024] = { 0 };
char art_disp[256] = { 0 };
char art_disp_2[256] = { 0 };
bool same_dir = false;
bool secure_type = false; // Make sure xml info doesn't stick with other types

char year_txt[32] = { 0 };
char desc_txt[1024] = { 0 };

bool isTunein = false;
bool isYggdrasil = false;
//bool isAnisonFM = false; //moved, NOTE: anison.fm wants to drop http support
bool isCVGM = false;
char linktoArt[8*1024] = { 0 };
char finalArt[8*1024] = { 0 };
char dupeArt[8*1024] = { 0 }; // For verifying updates
char dataofArt[] = "http://yggdrasilradio.net/api/";
char transactionid[16] = { 0 };
static bool yggNoUpdate = false;
//int cnt_trans = 0;
//char dataofArt[] = "http://192.168.0.6:12345/download.json"; //server test
char dataofANISON[] = "http://anison.fm/status.php?widget=true";
char dataofCVGM[] = "http://www.cvgm.net/demovibes/ajax/nowplaying/";
//char defaultArt[] = "http://cdn-radiotime-logos.tunein.com/s120196q.png";
//char datArtTunein[] = "http://feed.tunein.com/profiles/s120196/nowPlaying"; // fails sometimes

//bool use_thumbs = true;
bool artFailed = false; // Used to reduce number of http requests when we know there is no link.

//int debug_space = 0;
//int artCounter = 0;

extern u8 *pos_pic;

static void *ThumbThread (void *arg)
{
	GuiImageData *thumb = NULL;
	char *thumbBuffer = (char *)mem2_malloc(880*1024, MEM2_OTHER);
	thumbLoad = false;
	thumbThreadHalt = 0;
	// tunein json is less than 3KB, adjust?
	char *upArt = (char *)mem2_malloc(1024*8, MEM2_DESC);
	char *dlBNR = (char *)mem2_malloc(4, MEM2_DESC);
	// built-in sites, anison.fm max size is unknown.
	char *upArt_hard = (char *)mem2_malloc(1024*8, MEM2_DESC);

	while(!thumbThreadHalt)
	{
					// Avoid trying to load image if in the settings menu.
					//if(menuCurrent > MENU_BROWSE_ONLINEMEDIA)
						//thumbThreadHalt = 1;

					if(upArt && upArt_hard && isUpdateArt) {
							isUpdateArt = false;

						//NOTE: Changing all sprintf to snprintf gave me constant crashes.
						//Why? Maybe I should remove all snprintf to avoid random crashes?

						// Call art parsing function here.
						//memset solved crash when switching to settings from yggdrasil.
						memset(upArt, 0, 1024*8);
						memset(upArt_hard, 0, 1024*8);
						int read = 0;
						yggNoUpdate = false;
						
						read = (browser.selIndex && browser.selIndex->tunein != NULL) ?
							http_request(browser.selIndex->tunein, NULL, upArt, 1024*8, SILENT) : 0;
							//http_request("https://yggdrasilradio.net/api/", NULL, upArt, 1024*8, SILENT) : 0;
						char *pCh = NULL;
						
						// Skip tunein if specified by settings
						if((isYggdrasil && WiiSettings.yggdrasilQuality > YGG_TUNEIN)
							|| (isAnisonFM && WiiSettings.anisonfmQuality > ANISON_TUNEIN_ANISON))
							read = 0;

						// Modify json to grab the image link.
						if(read > 0) {
							sprintf(linktoArt, "%s", upArt);
							
							pCh = strstr(linktoArt, "http://cdn-album"); // for Tunein
							if(pCh) {
								//sprintf(linktoArt, "%s", pCh);
								snprintf(linktoArt, strlen(linktoArt), "%s", pCh);
								//strtok(linktoArt, "\",");
								char* loc_dot;
								loc_dot = strchr(linktoArt,0x22); // "
								if (loc_dot != NULL) {
									loc_dot-=1; // clip the 'g' in jpg
									*loc_dot = 0;
								} else
									artFailed = true;
							} else
								artFailed = true;
						} else
							artFailed = true;

#if 1

						if(pCh == NULL && isYggdrasil && WiiSettings.yggdrasilQuality > YGG_NONE) {
							artFailed = false;
							int read = 0;
							char ygg_merge[64] = { 0 };
							if(artFirst)
								transactionid[0] = 0;
							//char ygg_trans[8*1024] = { 0 };
							sprintf(ygg_merge, "%s?transactionid=%s", dataofArt, transactionid);
							read = http_request(ygg_merge, NULL, upArt_hard, 1024*8, SILENT); // use Yggdrasil site
							if(read > 0) {
								sprintf(linktoArt, "%s", upArt_hard);
								//sprintf(ygg_trans, "%s", upArt_hard);
							} else
								yggNoUpdate = true;

							//search for transactionid
							if(linktoArt[0] > 0) {
								char *dCh = strstr(linktoArt, "\"transactionid\"");
								if(dCh) {
									dCh+=18;
									snprintf(transactionid, 16, "%s", dCh);
									char* loc_dot;
									loc_dot = strchr(transactionid,'"');
									if (loc_dot != NULL) {
										*loc_dot = 0;
									}
									//printf("give me info: %sx%d,,", transactionid, read);
									//++cnt_trans;
									//printf("give me info: %dx%dx%s,,", cnt_trans, read, transactionid);
								}
							}
							
							if(WiiSettings.yggdrasilQuality != YGG_HI) {
								// For thumbs
								char *dCh = strstr(linktoArt, "songi"); // for site, thumb (more compatible)
								//dCh+=9;
								
								if(dCh) {
									dCh+=9;
									snprintf(linktoArt, strlen(linktoArt), "%s", dCh);
									char* loc_dot;
									loc_dot = strchr(linktoArt,',');
									if (loc_dot != NULL)
										*loc_dot = 0;
									else
										artFailed = true;
								} else
									artFailed = true;
							} else {
								// For full-res site
								char *dCh = strstr(linktoArt, "\"image\"");
								
								if(dCh) {
									dCh+=10;
									snprintf(linktoArt, strlen(linktoArt), "%s", dCh);
									char* loc_dot;
									loc_dot = strchr(linktoArt,'"'); // " gets both jpg and png
									if (loc_dot != NULL) {
									//	loc_dot-=1; // clip the 'g' in jpg
										*loc_dot = 0;
									} else
										artFailed = true;
								} else
									artFailed = true;
							}
						}
						else if(pCh == NULL && isAnisonFM && WiiSettings.anisonfmQuality > ANISON_TUNEIN_ONLY) {
							artFailed = false;
							int read = 0;
							read = http_request(dataofANISON, NULL, upArt_hard, 1024*8, SILENT); // use ANISON.FM site
							if(read > 0) {
								sprintf(linktoArt, "%s", upArt_hard);
							}
							
							char *dCh = strstr(linktoArt, "catalog");
							//dCh+=9;
							
							if(dCh) {
								dCh+=9;
								snprintf(linktoArt, strlen(linktoArt), "%s", dCh);
								char* loc_dot;
								loc_dot = strchr(linktoArt,'\\'); //0x5C
								if (loc_dot != NULL)
									*loc_dot = 0;
								else
									artFailed = true;
							} else
								artFailed = true;
						}
						else if(pCh == NULL && isCVGM) {
							artFailed = false;
							int read = 0;
							read = http_request(dataofCVGM, NULL, upArt_hard, 1024*8, SILENT); // use CVGM site
							if(read > 0) {
								sprintf(linktoArt, "%s", upArt_hard);
							}
							// NOTE: for some reason hot/thumb/ is getting added to the final link but it doesn't match
							// when I download the html file, site art works by chopping off those 10 characters.
							char *dCh = strstr(linktoArt, "><img src");
							//dCh+=32; // +10 for just the title
							
							if(dCh) {
								dCh+=32;
								snprintf(linktoArt, strlen(linktoArt), "%s", dCh);
								char* loc_dot;
								loc_dot = strchr(linktoArt,'"');
								if (loc_dot != NULL)
									*loc_dot = 0;
								else
									artFailed = true;
							} else
								artFailed = true;
						}
#endif
						//printf("give me info: %s", linktoArt);
						//test links
						//http://yggdrasilradio.net/images/albumart/az_B6177_Beatless_Tokyo Performance Doll.jpg
						//http://yggdrasilradio.net/images/albumart/az_B5275__Kawada Mami.jpg
						
						if(pCh == NULL && isYggdrasil) {
							switch(WiiSettings.yggdrasilQuality) {
								case YGG_HI:
									sprintf(finalArt, "http://yggdrasilradio.net/images/albumart/%s", linktoArt); // site highest quality
									//TODO: test -- no longer append g to url.
									//clipping .jpg and adding 'g' fixes reconnection after no image.
									//this creates a small issue because not every file has the correct ext.
									//e.g. http://yggdrasilradio.net/images/albumart/az_B71819__Kimura%20Yuki.na
									break;
								case YGG_THUMB_LARGE:
									sprintf(finalArt, "http://yggdrasilradio.net/images/albumart/largethumbs/%s.jpg", linktoArt); // site thumbs
									break;
								case YGG_TUNEIN:
								case YGG_THUMB:
									sprintf(finalArt, "http://yggdrasilradio.net/images/albumart/thumbs/%s.jpg", linktoArt); // site thumbs
									break;
							}
						} else if(pCh == NULL && isAnisonFM) {
							switch(WiiSettings.anisonfmQuality)
							{
								case ANISON_TUNEIN_ANISON:	sprintf(finalArt, "http://anison.fm/resources/poster/200/%s.jpg", linktoArt);
									break;
								case ANISON_JUST_ANISON:
								case ANISON_POSTER:
								case ANISON_POSTER_HI:
									sprintf(finalArt, "http://anison.fm/resources/poster/%d/%s.jpg", WiiSettings.anisonfmQuality, linktoArt);
									break;
							}
							//sprintf(finalArt, "http://anison.fm/resources/poster/200/%s.jpg", linktoArt); // anime poster
						} else if(pCh == NULL && isCVGM)
							sprintf(finalArt, "http://www.cvgm.net/static/media/screens%s", linktoArt); // site thumbs
						else
							sprintf(finalArt, "%sg", linktoArt); // tunein
						
						//printf("give me info: %s", finalArt);
						//artFailed = false;
						if(artFailed) {
							if(browser.selIndex && browser.selIndex->image)
								sprintf(finalArt, "%s", browser.selIndex->image);
							//else
								//finalArt[0] = '\0';
							artFailed = false;
						}
						
						// Only update art if the url is different.
						char * ach;
						ach = strstr (finalArt, dupeArt);
						//if(artFirst || (ach == NULL && !artFailed)) //not quite there
						if(ach == NULL || artFirst)
							update_art = true;
						if(yggNoUpdate)
							update_art = false;
						sprintf(dupeArt, "%s", finalArt);
						artFirst = false;
						
						//audiobarNowPlaying[0]->SetText(finalArt);
						//audiobarNowPlaying[1]->SetText(dupeArt);
						
						// Stress test
						//update_art = true; // always download art
						//++artCounter;
						// Report: #2620 runs, no problem so far (~4 hours)
					}
					
		if(thumbBuffer && thumbLoad)
		{
			thumbLoad = false;

			SuspendGui();
			//Only enable this if fades are off
			if(!cover_fade || !screensaverThreadHalt) {
				thumbImg->SetVisible(false);
				thumbImg->SetImage(NULL);
			}
			ResumeGui();

			if(thumb)
			{
				if(cover_fade != 0 && screensaverThreadHalt) {
					thumbImg->SetEffect(EFFECT_FADE, -cover_fade);
					// If the images load fast enough, the fade is useless
					do {
						usleep(50);
						//for some reason EFFECT_FADE is not reset when exiting ssaver
						if(!thumbImg->IsVisible())
							break;
					} while (thumbImg->GetEffect() == EFFECT_FADE);
				}
				
				delete thumb;
				thumb = NULL;
			}

			if(thumbIndex || embedded_pic || banner_pic)
			{
				BROWSERENTRY *loadIndex = thumbIndex;
				int read = 0;
				//if(!bannerSSactive && loadIndex->image && strncmp(loadIndex->image, "http:", 5) == 0) {
				bool isYtThumb = (loadIndex && loadIndex->file && strncmp(loadIndex->file, "yt://watch/", 11) == 0);
				if(!bannerSSactive && loadIndex && loadIndex->image && (isYtThumb || (browser.selIndex && browser.selIndex->file && strncmp(browser.selIndex->file, "http:", 5) == 0))) {
					if(isYtThumb) {
						read = IsNetworkInitialized() ? http_get_fast(loadIndex->image, thumbBuffer, 256*1024) : 0;
					} else {
					if(isTunein || isYggdrasil || isAnisonFM || isCVGM) {
						read = IsNetworkInitialized() ? http_request(finalArt, NULL, thumbBuffer, 880*1024, SILENT) : 0;
						// If art downloading fails fallback to xml image.
						if(read < 1) {
							read = loadIndex->image[0] == 'h' ? http_request(loadIndex->image, NULL, thumbBuffer, 880*1024, SILENT)
							//load from sd or usb
							: LoadFile(thumbBuffer, 880*1024, loadIndex->image, SILENT);
						}
					} else
						read = loadIndex->image[0] == 'h' ? http_request(loadIndex->image, NULL, thumbBuffer, 880*1024, SILENT)
							//load from sd or usb
							: LoadFile(thumbBuffer, 880*1024, loadIndex->image, SILENT);
					}
					
					if(!isYtThumb && loadIndex->xml)
						LoadThumbsFileHTTP(loadIndex->xml);
					
					if (WiiSettings.numThumb > 0) {
						sprintf(year_txt, "%s", WiiSettings.yearNum);
						sprintf(desc_txt, "%s", WiiSettings.descTxt);
						
						WiiSettings.numThumb = 0;
						if(WiiSettings.descTxt && WiiSettings.yearNum) {
						// PLX XMLs would leak otherwise
							mem2_free(WiiSettings.descTxt, MEM2_DESC);
							mem2_free(WiiSettings.yearNum, MEM2_DESC);
						}
					}
					if(!isYtThumb) {
						loadIndex->year = mem2_strdup(year_txt, MEM2_DESC);
						loadIndex->desc = mem2_strdup(desc_txt, MEM2_DESC);
						mem2_free(loadIndex->year, MEM2_DESC);
						mem2_free(loadIndex->desc, MEM2_DESC);
					}
					secure_type = false;
				} else if(!bannerSSactive && loadIndex->image && strncmp(loadIndex->image, "smb", 3) == 0) // SMB crashes
					read = 0;
				else if(!bannerSSactive) {
					StripExt(loadIndex->image);
					StripExt(loadIndex->xml);
					sprintf(art_disp, loadIndex->image); // Copy regular path
					char *slash = strrchr(loadIndex->image, '/');
					if(slash) snprintf(loadIndex->image, 256, "%s", slash+1);
					char *slash_2 = strrchr(loadIndex->xml, '/');
					if(slash_2) snprintf(loadIndex->xml, 256, "%s", slash_2+1);
					sprintf(art_disp_2, loadIndex->xml); // For LoadThumbsFile to always load xml
					
					sprintf(locate_paths, "%s%s.xml", WiiSettings.artworkFolder, art_disp_2);
				//	usleep(6000);
					LoadThumbsFile(locate_paths);
				/*	LoadThumbsFile(locate_paths);
					LoadThumbsFile(locate_paths);
					LoadThumbsFile(locate_paths);
					LoadThumbsFile(locate_paths); */
					//memset(locate_paths,0,strlen(locate_paths));
					//printf("THUMBS: %s", locate_paths);
					if (WiiSettings.numThumb > 0) {
						int rand_jpg = rand_r(&get_inf) % (WiiSettings.numThumb + 1 - 1) + 1;
						if(forceArtVal > 0)
							rand_jpg = forceArtVal > WiiSettings.numThumb ? 1 : forceArtVal;
						
						/* art_disp_2 has the og title(without the _xx appended)
						 * so it's the best way to maintain the actual_path fresh. */
						sprintf(actual_path, "%s%s_%02d.jpg", WiiSettings.artworkFolder, art_disp_2, rand_jpg);
						sprintf(year_txt, "%s", WiiSettings.yearNum);
						sprintf(desc_txt, "%s", WiiSettings.descTxt);
						mem2_free(WiiSettings.descTxt, MEM2_DESC);
						mem2_free(WiiSettings.yearNum, MEM2_DESC);
						
					//	++get_num;
				//		printf("THUMBS: %s", actual_path);
						WiiSettings.numThumb = 0;
						same_dir = false;
						secure_type = false;
					} else {
						// Try to look for regular art.
						sprintf(actual_path, "%s%s.jpg", WiiSettings.artworkFolder, loadIndex->image);
						struct stat st;
						if(stat(actual_path, &st) == 0) {
							same_dir = false;
							secure_type = true;
						} else
							same_dir = true;
					}
					if (same_dir) {
						sprintf(actual_path, "%s.jpg", art_disp);
						same_dir = false;
						secure_type = true;
					}
					loadIndex->year = mem2_strdup(year_txt, MEM2_DESC);
					loadIndex->desc = mem2_strdup(desc_txt, MEM2_DESC);
					loadIndex->image = mem2_strdup(actual_path, MEM2_BROWSER);
					read = LoadFile(thumbBuffer, 880*1024, actual_path, SILENT);
					mem2_free(loadIndex->year, MEM2_DESC);
					mem2_free(loadIndex->desc, MEM2_DESC);
					//memset(art_disp,0,strlen(art_disp));
					//memset(art_disp_2,0,strlen(art_disp_2));
					//memset(actual_path,0,strlen(actual_path));
				//	printf("THUMBS: %s", loadIndex->year);
				
				
				}
				//banner pic
					if(banner_pic == 1) {
						//http banners
						if(WiiSettings.onlineBanners) {
							int BNRread = 0;
							BNRread = http_request(onlineBNR, NULL, dlBNR, 4, SILENT);
							if(BNRonce) {
								BNRonce = false;
								if(BNRread) {
									uint16_t value = (dlBNR[0] << 8) | dlBNR[1];
									WiiSettings.bannerLimit = value;
									
									// remove the file from the link
									char* loc_dot;
									loc_dot = strrchr(onlineBNR, 0x2F); // /
									if (loc_dot != NULL)
										*loc_dot = 0;
								}
							}
						}
						//testing every banner
				//		if(cnt_tes > WiiSettings.bannerLimit) {
				//			cnt_tes = 0;
				//			shuffleOnce = true;
				//		}
						if(shuffleOnce) {
							ShuffleBanners();
							shuffleOnce = false;
						}
						if(!WiiSettings.onlineBanners) {
						#if 0
							sprintf(banner_path,"%s%04d.jpg", WiiSettings.bannerFolder, numarray[cnt_tes]);
							read = LoadFile(thumbBuffer, 880*1024, banner_path, SILENT);
						#else
							// Do it regardless of name
							DIR *dir;
							struct dirent *entry;
							dir = opendir(WiiSettings.bannerFolder);
							if (dir!=NULL) {
								u32 index = 0;
								
								while ((entry = readdir(dir)))
								{
									size_t length = strlen(entry->d_name);
									int i = 0;
									while(entry->d_name[i] != 0)
									{
										if(entry->d_name[i] == 0x2F) { // assume dir
											length = 0;
											break;
										}
										++i;
									}
									if(length < 4)
										continue;
									
									if (numarray[cnt_tes]==index++)
										break;
								}
								
								sprintf(banner_path,"%s%s", WiiSettings.bannerFolder, entry->d_name);
								closedir(dir);
								read = LoadFile(thumbBuffer, 880*1024, banner_path, SILENT);
								
								if(cnt_tes > (WiiSettings.bannerLimit-2)) {
									cnt_tes = 0;
									shuffleOnce = true;
								}
							}
						#endif
						} else {
							sprintf(banner_path,"%s/%04d.jpg", onlineBNR, numarray[cnt_tes]);
							read = http_request(banner_path, NULL, thumbBuffer, 880*1024, SILENT);
						}
						cnt_tes++;
						//read = LoadFile(thumbBuffer, 880*1024, "sd1:/apps/wiimc/Toradora!_03.jpg", SILENT);
						//banner_pic = 0;
						
						// avoid embedded pictures from showing up.
						if(embedded_pic) {
							embedded_pic = 0;
							if(pos_pic) mem2_free(pos_pic, MEM2_OTHER);
						}
					}

				//if(read > 0 && loadIndex == thumbIndex) // file loaded and index has not changed
				if((read > 0 && loadIndex == thumbIndex) || (pos_pic && embedded_pic) || (read > 0 && banner_pic)) // file loaded and index has not changed
				{
					if(!embedded_pic)
						thumb = new GuiImageData((u8 *)thumbBuffer, read, GX_TF_RGBA8);
					else {
						thumb = new GuiImageData((u8 *)pos_pic, 1.5*1024*1024, GX_TF_RGBA8);
						if(pos_pic) mem2_free(pos_pic, MEM2_OTHER);
					}
					embedded_pic = 0;
					banner_pic = 0;
					
					if(thumb->GetImage())
					{
						//Store current height for screensaver
						thumbHeight = thumb->GetHeight();
						SuspendGui();
						thumbImg->SetImage(thumb);
						if (loadIndex && loadIndex->file && strncmp(loadIndex->file, "yt://watch/", 11) == 0)
						{
							thumbImg->SetAlignment(ALIGN_RIGHT, ALIGN_TOP);
							thumbImg->SetPosition(-14, 130);
							thumbImg->SetScale(152, 86);
						}
						else if (thumbImg->GetWidth() == 256)
							thumbImg->SetScale(256, screenheight-100);
						else
							thumbImg->SetScale(188, screenheight-100);
						
						//Fade in effect makes scrolling through art not flashy
						if(cover_fade != 0 && screensaverThreadHalt)
							thumbImg->SetEffect(EFFECT_FADE, cover_fade);
						
						//For ss set to full
						if((!screensaverThreadHalt && WiiSettings.screensaverArt >= ART_FULL) ||
							(!screensaverThreadHalt && menuCurrent == MENU_BROWSE_VIDEOS && WiiSettings.bannerLimit != 0)) {
							thumbImg->SetAlignment(ALIGN_CENTRE, ALIGN_MIDDLE);
							thumbImg->SetPosition(((thumbImg->GetWidth()*thumbImg->GetScaleX())-screenwidth)/2, (448-screenheight)/2);
							thumbImg->SetScale(448, screenheight-32);
						}
						
						//Video tab screensaver = banners
						if(!screensaverThreadHalt && menuCurrent == MENU_BROWSE_VIDEOS && WiiSettings.bannerLimit != 0) {
							thumbImg->SetAlignment(ALIGN_CENTRE, ALIGN_MIDDLE);
							thumbImg->SetPosition(((thumbImg->GetWidth()*thumbImg->GetScaleX())-screenwidth)/2, (448-screenheight)/2);
							thumbImg->SetScale(978, 550);
							
							//fade-in effect
							for(int j = 255; j >= 0; j -= 15)
							{
								//Avoid issue with scaling in 4:3 mode
								if(CONF_GetAspectRatio() != CONF_ASPECT_16_9) {
									for(int j = 255; j >= 0; j -= 15)
									{
										mainWindow->Draw();
										Menu_DrawRectangle(0,0,screenwidth,screenheight,(GXColor){0, 0, 0, j},1);
										Menu_Render();
									}
									break;
								}
								GX_SetZMode(GX_TRUE, GX_LEQUAL, GX_TRUE);
								GX_SetColorUpdate(GX_TRUE);
								GX_DrawDone();
								if (flip_pending) {
									VIDEO_SetNextFramebuffer(xfb[whichfb]);
									VIDEO_Flush();
									whichfb ^= 1;
									flip_pending = false;
									VIDEO_WaitVSync();
								}
		
								int half_ht = vmode->efbHeight; // >> 2 causes trouble, but let's not do height.
								int half_wh = vmode->fbWidth / 2;
								bool pad_wh = (half_wh / 8) % 2;
								int corr_wh = half_wh + (8 * pad_wh);
								int y = 0;
								for (int x = 0; x < 2; x++)
								{
									int hor_offset = (half_wh - (8 * pad_wh)) * x;

									GX_SetScissor(hor_offset, half_ht * y, corr_wh + ((8 * pad_wh) * x), half_ht);
									GX_SetScissorBoxOffset(hor_offset, half_ht * y);
									GX_SetDispCopySrc(0, 0, corr_wh, half_ht);

									mainWindow->Draw();
									Menu_DrawRectangle(0,0,screenwidth,screenheight,(GXColor){0, 0, 0, j},1);

          							u32 xfb_offset = (((vmode->fbWidth * VI_DISPLAY_PIX_SZ) * (vmode->xfbHeight / 2)) * y) + ((half_wh * VI_DISPLAY_PIX_SZ) * x);
									GX_CopyDisp((void *)((u32)xfb[whichfb] + xfb_offset), GX_TRUE);
								}
							}
						}
						
						// Should work but because of the 768px difference I increase it depending on size.
						//thumbImg->SetScaleX(thumbImg->GetWidth() == 256 ? (float)192/thumbImg->GetWidth() : (float)138/thumbImg->GetWidth());
						
						//printf("get that width: %.4f", thumbImg->GetScaleX());
						thumbHeight *= thumbImg->GetScaleY();
						//banner ss, I think this was to avoid a glitch
						//but it makes the banner ss black screen unless cover art is loaded.
					//	if(!screensaverThreadHalt && menuCurrent == MENU_BROWSE_VIDEOS)
					//		;
					//	else
						thumbImg->SetVisible(true);
						
						if(WiiSettings.descTxt != NULL && !secure_type)  // NOTE: Is this necessary?
							fileInfo->SetText(WiiSettings.descTxt);
						if(WiiSettings.yearNum != NULL && !secure_type)
							fileYear->SetText(WiiSettings.yearNum);
						
						ResumeGui();
					}
					else
					{
						delete thumb;
						thumb = NULL;
					}
				}
			}
		}
		usleep(THREAD_SLEEP);
	}
	if(thumb) delete thumb;
	if(thumbBuffer) mem2_free(thumbBuffer, MEM2_OTHER);
	if(upArt) mem2_free(upArt, MEM2_DESC);
	if(dlBNR) mem2_free(dlBNR, MEM2_DESC);
	if(upArt_hard) mem2_free(upArt_hard, MEM2_DESC);
	//if(pos_pic) mem2_free(pos_pic, MEM2_OTHER);
	return NULL;
}

static int LoadNewFile()
{
	if(!ChangeInterface(loadedFile, NOTSILENT))
		return 0;

	isLoadingFile = true;

	ResetVideos();
	DisableVideoImg();
	tls_set_debug_error("");
	LoadMPlayerFile();
	artFirst = true; // For radio stream

	audiobarNowPlaying[1]->SetText(NULL);
	audiobarNowPlaying[2]->SetText(NULL);
	audiobarNowPlaying[3]->SetText(NULL);
	
	//dynamic themes, this is too much
/*	if(isDynamic) {
		sprintf(curTheme, "%s", "dynamic");
		ChangeTheme();
	} */

	// wait until MPlayer is ready to take control (or return control)
	while(!guiShutdown && controlledbygui != 1)
		usleep(THREAD_SLEEP);

	if(guiShutdown)
	{
		browserMusic.selIndex = NULL;
		PopulateVideoPlaylist();
		
		isLoadingFile = false;
		return 1; // playing a video
	}

	// failed or we are playing audio
	ResumeDeviceThread();

	if(!wiiAudioOnly())
	{
		/* Automatic Download-Then-Play fallback if HTTP/HTTPS streaming fails */
		static bool g_inDlFallback = false;
		if(!g_inDlFallback && wii_error != 1 &&
		   (strncmp(loadedFile, "http://", 7) == 0 || strncmp(loadedFile, "https://", 8) == 0) &&
		   strstr(loadedFile, ".m3u8") == NULL && strstr(loadedFile, "manifest/hls") == NULL &&
		   strstr(loadedFileDisplay, "LIVE") == NULL)
		{
			char saveDir[256];
			const char *ap = appPath;
			const char *colon = strchr(ap, ':');
			if(colon && (size_t)(colon - ap) < 16)
			{
				size_t plen = (size_t)(colon - ap) + 1;
				memcpy(saveDir, ap, plen);
				strcpy(saveDir + plen, "/wiitube");
			}
			else strcpy(saveDir, "sd:/wiitube");
			{ int _md = FindDevice(saveDir); if (_md >= 0 && devoptab_list[_md] && devoptab_list[_md]->mkdir_r) mkdir(saveDir, 0777); }
			char tmpPath[300];
			snprintf(tmpPath, sizeof(tmpPath), "%s/tmp_play.mp4", saveDir);
			remove(tmpPath);
			FILE *f = fopen(tmpPath, "wb");
			if(f)
			{
				http_set_read_timeout_ms(120000);
				ShowAction("Downloading video...");
			u32 got = http_request(loadedFile, f, NULL, 250 * 1024 * 1024, true);
			CancelAction();
				http_set_read_timeout_ms(15000);
				fclose(f);
				if(got > 4096)
				{
					strncpy(loadedFile, tmpPath, 2047);
					loadedFile[2047] = 0;
					strcpy(loadedDevice, "sd");
					wiiSetAudioStream(NULL);
					g_inDlFallback = true;
					int r2 = LoadNewFile();
					g_inDlFallback = false;
					if(r2 == 1) return 1;
				}
				else remove(tmpPath);
			}
		}

		browserMusic.selIndex = NULL;

		if(wii_error == 1)
			ErrorPrompt("Resolution exceeds maximum allowed (1024x720)!");
		else
		{
			const char *de = tls_debug_error();
			ErrorPrompt((de && de[0]) ? de : "Error loading file!");
		}

		isLoadingFile = false;
		return 0;
	}

	// we are playing audio

	// clear any play icons
	BROWSERENTRY *i = browser.first;
	while(i)
	{
		if(i->icon == ICON_PLAY)
		{
			if(menuCurrent == MENU_BROWSE_ONLINEMEDIA)
				i->icon = ICON_NONE;
			else if(MusicPlaylistFind(i))
				i->icon = ICON_FILE_CHECKED;
			else
				i->icon = ICON_FILE;
		}
		i = i->next;
	}

	FindFile(); // try to find this file
	findLoadedFile = 2; // trigger browser to update

	wiiSetVolume(WiiSettings.volume);

	if(wiiIsPaused())
		wiiPause(); // unpause playback

	// update the audio bar
	if(wiiGetTimeLength() > 0)
	{
		audiobarProgressBtn->SetVisible(true);
		audiobarProgressBtn->SetState(STATE_DEFAULT);
		audiobarProgressMidImg->SetVisible(true);
	}
	else // this is a stream - hide progress bar
	{
		audiobarProgressBtn->SetVisible(false);
		audiobarProgressBtn->SetState(STATE_DISABLED);
		audiobarProgressLeftImg->SetVisible(false);
		audiobarProgressMidImg->SetVisible(false);
		audiobarProgressLineImg->SetVisible(false);
		audiobarProgressRightImg->SetVisible(false);
	}
	isLoadingFile = false;
	return 2; // playing audio
}

static void HideAudioVolumeLevelBar();

static GuiFileBrowser *fileBrowser = NULL;

void UpdateBrowser()
{
	if(!fileBrowser)
		return;
	
	fileBrowser->TriggerUpdate();
}

/* Full-screen YouTube card grid (thumbnails sitting ON TOP of title + view count).
 * Returns true if user clicked a video (fills outVid/outTitle). */
static GuiWindow *g_startupSplashWin = NULL;
static GuiImage *g_startupSplashBg = NULL;
static GuiImageData *g_startupSplashLogoData = NULL;
static GuiImage *g_startupSplashLogo = NULL;
static GuiText *g_startupSplashTxt = NULL;

static void StartStartupLogoSplash()
{
	if(g_startupSplashWin || !mainWindow || guiShutdown) return;
	g_startupSplashWin = new GuiWindow(screenwidth, screenheight);
	g_startupSplashWin->SetAlignment(ALIGN_LEFT, ALIGN_TOP);
	g_startupSplashWin->SetPosition(0, 0);

	g_startupSplashBg = new GuiImage(4, 4, (GXColor){0, 0, 0, 255});
	g_startupSplashBg->SetAlignment(ALIGN_LEFT, ALIGN_TOP);
	g_startupSplashBg->SetPosition(0, 0);
	g_startupSplashBg->SetScaleX((float)screenwidth / 4.0f);
	g_startupSplashBg->SetScaleY((float)screenheight / 4.0f);
	g_startupSplashWin->Append(g_startupSplashBg);

	g_startupSplashLogoData = new GuiImageData(logo_large_png);
	g_startupSplashLogo = new GuiImage(g_startupSplashLogoData);
	g_startupSplashLogo->SetAlignment(ALIGN_CENTRE, ALIGN_MIDDLE);
	g_startupSplashLogo->SetPosition(0, -16);
	if(g_startupSplashLogo->GetWidth() > 380)
	{
		float sc = 380.0f / (float)g_startupSplashLogo->GetWidth();
		g_startupSplashLogo->SetScale(sc);
	}
	g_startupSplashWin->Append(g_startupSplashLogo);

	g_startupSplashTxt = new GuiText("Loading...", 20, (GXColor){170, 170, 170, 255});
	g_startupSplashTxt->SetAlignment(ALIGN_CENTRE, ALIGN_MIDDLE);
	g_startupSplashTxt->SetPosition(0, 82);
	g_startupSplashWin->Append(g_startupSplashTxt);

	SuspendGui();
	mainWindow->Append(g_startupSplashWin);
	ResumeGui();
}

static void CloseStartupLogoSplash()
{
	if(!g_startupSplashWin) return;
	SuspendGui();
	if(mainWindow) mainWindow->Remove(g_startupSplashWin);
	ResumeGui();
	delete g_startupSplashTxt; g_startupSplashTxt = NULL;
	delete g_startupSplashLogo; g_startupSplashLogo = NULL;
	delete g_startupSplashLogoData; g_startupSplashLogoData = NULL;
	delete g_startupSplashBg; g_startupSplashBg = NULL;
	delete g_startupSplashWin; g_startupSplashWin = NULL;
}

/* YouTube Shorts viewer inside content pane with right-side Up/Down arrows and D-Pad support. */
static GuiImageData *g_emojiData[8] = {NULL};
static void InitEmojiIcons();
static void ShowVideoLikeAction(const char *videoId);
static void ShowVideoCommentsDialog(const char *videoId, const char *title);

static bool ShowYouTubeShortsViewer(YTVideoCard *initialShorts, int initialCount,
                                    char *outVid, size_t outVidCap,
                                    char *outTitle, size_t outTitleCap)
{
	if(!initialShorts || initialCount <= 0) return false;
	const int MAX_SHORTS = 64;
	static YTVideoCard shorts[64];
	static char seenIds[64][32];
	int count = 0;
	int seenCount = 0;
	int nextSeed = 3;
	for(int i = 0; i < initialCount && count < MAX_SHORTS; i++)
	{
		shorts[count] = initialShorts[i];
		snprintf(seenIds[seenCount++], 32, "%s", initialShorts[i].videoId);
		count++;
	}
	outVid[0] = 0;
	outTitle[0] = 0;
	int idx = 0;
	bool picked = false;

	GuiImageData *thumbData = NULL;
	GuiImage *thumbImg = NULL;
	char fetchedUrl[256] = {0};

	int paneX = 64;
	int paneY = 89;
	int paneW = screenwidth - paneX;
	int paneH = screenheight - paneY;

	while(!guiShutdown)
	{
		if(shorts[idx].thumbUrl[0] && strcmp(fetchedUrl, shorts[idx].thumbUrl) != 0)
		{
			strncpy(fetchedUrl, shorts[idx].thumbUrl, sizeof(fetchedUrl) - 1);
			fetchedUrl[sizeof(fetchedUrl) - 1] = 0;
			if(thumbImg) { delete thumbImg; thumbImg = NULL; }
			if(thumbData) { delete thumbData; thumbData = NULL; }
			char *tbuf = (char *)mem2_malloc(65536, MEM2_OTHER);
			if(tbuf)
			{
				u32 tn = http_get_fast(shorts[idx].thumbUrl, tbuf, 65536);
				if(tn > 128)
				{
					GuiImageData *td = new GuiImageData((u8 *)tbuf, (int)tn, GX_TF_RGBA8);
					if(td && td->GetImage())
					{
						thumbData = td;
						thumbImg = new GuiImage(td);
					}
					else if(td) delete td;
				}
				mem2_free(tbuf, MEM2_OTHER);
			}
		}

		GuiWindow sw(paneW, paneH);
		sw.SetAlignment(ALIGN_LEFT, ALIGN_TOP);
		sw.SetPosition(paneX, paneY);

		GuiImage bg(4, 4, (GXColor){12, 12, 12, 255});
		bg.SetScaleX((float)paneW / 4.0f);
		bg.SetScaleY((float)paneH / 4.0f);
		sw.Append(&bg);

		GuiImage redDot(4, 4, (GXColor){230, 32, 32, 255});
		redDot.SetAlignment(ALIGN_LEFT, ALIGN_TOP); redDot.SetPosition(16, 14);
		redDot.SetScaleX(10.0f / 4.0f); redDot.SetScaleY(16.0f / 4.0f);
		sw.Append(&redDot);
		GuiText hdr("Shorts", 20, (GXColor){255, 255, 255, 255});
		hdr.SetAlignment(ALIGN_LEFT, ALIGN_TOP); hdr.SetPosition(34, 10);
		sw.Append(&hdr);

		/* Authentic centered 9:16 vertical YouTube Shorts player card */
		int cardW = 204;
		int cardH = 342;
		int cardX = (paneW - cardW) / 2 - 22;
		int cardY = 12;
		GuiImage cardFrame(4, 4, (GXColor){20, 20, 24, 255});
		cardFrame.SetAlignment(ALIGN_LEFT, ALIGN_TOP);
		cardFrame.SetPosition(cardX, cardY);
		cardFrame.SetScaleX((float)cardW / 4.0f);
		cardFrame.SetScaleY((float)cardH / 4.0f);
		sw.Append(&cardFrame);

		if(thumbImg)
		{
			thumbImg->SetAlignment(ALIGN_LEFT, ALIGN_TOP);
			thumbImg->SetPosition(cardX + 4, cardY + 4);
			thumbImg->SetScale(cardW - 8, cardH - 96);
			sw.Append(thumbImg);
		}

		/* Bottom dark overlay scrim inside the 9:16 Short frame */
		GuiImage scrim(4, 4, (GXColor){0, 0, 0, 210});
		scrim.SetAlignment(ALIGN_LEFT, ALIGN_TOP);
		scrim.SetPosition(cardX, cardY + cardH - 98);
		scrim.SetScaleX((float)cardW / 4.0f);
		scrim.SetScaleY(98.0f / 4.0f);
		sw.Append(&scrim);

		GuiText titleTxt(shorts[idx].title, 13, (GXColor){255, 255, 255, 255});
		titleTxt.SetAlignment(ALIGN_LEFT, ALIGN_TOP);
		titleTxt.SetPosition(cardX + 10, cardY + cardH - 88);
		titleTxt.SetWrap(true, cardW - 20);
		sw.Append(&titleTxt);

		GuiText metaTxt(shorts[idx].meta, 11, (GXColor){190, 198, 214, 255});
		metaTxt.SetAlignment(ALIGN_LEFT, ALIGN_TOP);
		metaTxt.SetPosition(cardX + 10, cardY + cardH - 28);
		metaTxt.SetMaxWidth(cardW - 20);
		sw.Append(&metaTxt);

		/* Bottom-left creator info & Subscribe pill (matching YouTube Shorts layout) */
		char sChLbl[48];
		snprintf(sChLbl, sizeof(sChLbl), "%.26s", shorts[idx].meta[0] ? shorts[idx].meta : "Creator");
		GuiText sChTxt(sChLbl, 11, (GXColor){235, 238, 245, 255});
		sChTxt.SetAlignment(ALIGN_LEFT, ALIGN_BOTTOM); sChTxt.SetPosition(10, -82); sChTxt.SetMaxWidth(cardX - 18);
		sw.Append(&sChTxt);
		GuiImage sSubBg(4, 4, (GXColor){245, 245, 245, 255}); sSubBg.SetScaleX(74.0f / 4.0f); sSubBg.SetScaleY(22.0f / 4.0f);
		GuiImage sSubBgO(4, 4, (GXColor){210, 210, 215, 255}); sSubBgO.SetScaleX(74.0f / 4.0f); sSubBgO.SetScaleY(22.0f / 4.0f);
		GuiText sSubTxt("Subscribe", 10, (GXColor){15, 15, 18, 255});
		GuiButton sSubBtn(74, 22); sSubBtn.SetAlignment(ALIGN_LEFT, ALIGN_BOTTOM); sSubBtn.SetPosition(10, -54);
		sSubBtn.SetImage(&sSubBg); sSubBtn.SetImageOver(&sSubBgO); sSubBtn.SetLabel(&sSubTxt); sSubBtn.SetTrigger(trigA);
		sw.Append(&sSubBtn);
		GuiText sLeftTitle(shorts[idx].title, 10, (GXColor){200, 204, 214, 255});
		sLeftTitle.SetAlignment(ALIGN_LEFT, ALIGN_BOTTOM); sLeftTitle.SetPosition(10, -14);
		sLeftTitle.SetWrap(true, cardX - 18);
		sw.Append(&sLeftTitle);

		/* Right-side YouTube Shorts vertical action rail: Like, Comments, Save */
		InitEmojiIcons();
		int rx = cardX + cardW + 10;
		GuiImage rLkBg(4, 4, (GXColor){40, 40, 46, 255}); rLkBg.SetScaleX(42.0f / 4.0f); rLkBg.SetScaleY(42.0f / 4.0f);
		GuiImage rLkBgO(4, 4, (GXColor){168, 36, 56, 255}); rLkBgO.SetScaleX(42.0f / 4.0f); rLkBgO.SetScaleY(42.0f / 4.0f);
		GuiButton rLkBtn(42, 42); rLkBtn.SetAlignment(ALIGN_LEFT, ALIGN_TOP); rLkBtn.SetPosition(rx, cardY + 128);
		rLkBtn.SetImage(&rLkBg); rLkBtn.SetImageOver(&rLkBgO);
		GuiImage *rLkIcon = NULL;
		if(g_emojiData[3] && g_emojiData[3]->GetImage()) {
			rLkIcon = new GuiImage(g_emojiData[3]);
			rLkIcon->SetAlignment(ALIGN_CENTRE, ALIGN_MIDDLE); rLkIcon->SetScale(20, 20);
			rLkBtn.SetIcon(rLkIcon);
		}
		rLkBtn.SetTrigger(trigA); sw.Append(&rLkBtn);

		GuiImage rCmBg(4, 4, (GXColor){40, 40, 46, 255}); rCmBg.SetScaleX(42.0f / 4.0f); rCmBg.SetScaleY(42.0f / 4.0f);
		GuiImage rCmBgO(4, 4, (GXColor){78, 86, 108, 255}); rCmBgO.SetScaleX(42.0f / 4.0f); rCmBgO.SetScaleY(42.0f / 4.0f);
		GuiText rCmTxt("Cmt", 10, (GXColor){255, 255, 255, 255});
		GuiButton rCmBtn(42, 42); rCmBtn.SetAlignment(ALIGN_LEFT, ALIGN_TOP); rCmBtn.SetPosition(rx, cardY + 180);
		rCmBtn.SetImage(&rCmBg); rCmBtn.SetImageOver(&rCmBgO); rCmBtn.SetLabel(&rCmTxt); rCmBtn.SetTrigger(trigA);
		sw.Append(&rCmBtn);

		GuiImage rSvBg(4, 4, (GXColor){40, 40, 46, 255}); rSvBg.SetScaleX(42.0f / 4.0f); rSvBg.SetScaleY(42.0f / 4.0f);
		GuiImage rSvBgO(4, 4, (GXColor){78, 86, 108, 255}); rSvBgO.SetScaleX(42.0f / 4.0f); rSvBgO.SetScaleY(42.0f / 4.0f);
		GuiText rSvTxt("Save", 10, (GXColor){255, 255, 255, 255});
		GuiButton rSvBtn(42, 42); rSvBtn.SetAlignment(ALIGN_LEFT, ALIGN_TOP); rSvBtn.SetPosition(rx, cardY + 232);
		rSvBtn.SetImage(&rSvBg); rSvBtn.SetImageOver(&rSvBgO); rSvBtn.SetLabel(&rSvTxt); rSvBtn.SetTrigger(trigA);
		sw.Append(&rSvBtn);

		/* Play Short button */
		GuiImage playBg(4, 4, (GXColor){245, 245, 245, 255});
		playBg.SetScaleX(180.0f / 4.0f);
		playBg.SetScaleY(36.0f / 4.0f);
		GuiImage playBgO(4, 4, (GXColor){200, 200, 200, 255});
		playBgO.SetScaleX(180.0f / 4.0f);
		playBgO.SetScaleY(36.0f / 4.0f);
		GuiText playTxt("Play Short", 16, (GXColor){15, 15, 15, 255});
		GuiButton playBtn(180, 36);
		playBtn.SetAlignment(ALIGN_LEFT, ALIGN_TOP);
		playBtn.SetPosition(cardX + 12, cardY + 12);
		playBg.SetScaleX(44.0f / 4.0f); playBg.SetScaleY(30.0f / 4.0f);
		playBgO.SetScaleX(44.0f / 4.0f); playBgO.SetScaleY(30.0f / 4.0f);
		playTxt.SetText(">");
		playBtn.SetImage(&playBg);
		playBtn.SetImageOver(&playBgO);
		playBtn.SetLabel(&playTxt);
		playBtn.SetTrigger(trigA);
		sw.Append(&playBtn);

		GuiImage backBg(4, 4, (GXColor){52, 52, 52, 255});
		backBg.SetScaleX(120.0f / 4.0f);
		backBg.SetScaleY(36.0f / 4.0f);
		GuiImage backBgO(4, 4, (GXColor){105, 105, 105, 255});
		backBgO.SetScaleX(120.0f / 4.0f);
		backBgO.SetScaleY(36.0f / 4.0f);
		GuiText backTxt("Back (B)", 14, (GXColor){255, 255, 255, 255});
		GuiButton backBtn(120, 36);
		backBtn.SetAlignment(ALIGN_LEFT, ALIGN_BOTTOM);
		backBtn.SetPosition(cardX + 196, -14);
		backBtn.SetImage(&backBg);
		backBtn.SetImageOver(&backBgO);
		backBtn.SetLabel(&backTxt);
		backBtn.SetTrigger(trigB);
		sw.Append(&backBtn);

		/* Far-right edge Up/Down swipe arrows pinned flush to right edge */
		GuiImage upBg(4, 4, (GXColor){48, 48, 56, 255}); upBg.SetScaleX(48.0f / 4.0f); upBg.SetScaleY(54.0f / 4.0f);
		GuiImage upBgO(4, 4, (GXColor){96, 102, 120, 255}); upBgO.SetScaleX(48.0f / 4.0f); upBgO.SetScaleY(54.0f / 4.0f);
		GuiText upTxt("^", 24, (GXColor){255, 255, 255, 255});
		GuiButton upBtn(48, 54); upBtn.SetAlignment(ALIGN_RIGHT, ALIGN_MIDDLE); upBtn.SetPosition(-6, -34);
		upBtn.SetImage(&upBg); upBtn.SetImageOver(&upBgO); upBtn.SetLabel(&upTxt); upBtn.SetTrigger(trigA);
		sw.Append(&upBtn);

		GuiImage dnBg(4, 4, (GXColor){48, 48, 56, 255}); dnBg.SetScaleX(48.0f / 4.0f); dnBg.SetScaleY(54.0f / 4.0f);
		GuiImage dnBgO(4, 4, (GXColor){96, 102, 120, 255}); dnBgO.SetScaleX(48.0f / 4.0f); dnBgO.SetScaleY(54.0f / 4.0f);
		GuiText dnTxt("v", 24, (GXColor){255, 255, 255, 255});
		GuiButton dnBtn(48, 54); dnBtn.SetAlignment(ALIGN_RIGHT, ALIGN_MIDDLE); dnBtn.SetPosition(-6, 34);
		dnBtn.SetImage(&dnBg); dnBtn.SetImageOver(&dnBgO); dnBtn.SetLabel(&dnTxt); dnBtn.SetTrigger(trigA);
		sw.Append(&dnBtn);

		SuspendGui();
		mainWindow->Append(&sw);
		ResumeGui();

		int action = 0;
		while(action == 0 && !guiShutdown)
		{
			usleep(THREAD_SLEEP);
			if(playBtn.GetState() == STATE_CLICKED) action = 1;
			else if(backBtn.GetState() == STATE_CLICKED) action = 2;
			else if(upBtn.GetState() == STATE_CLICKED) action = 3;
			else if(dnBtn.GetState() == STATE_CLICKED) action = 4;
			else if(rLkBtn.GetState() == STATE_CLICKED) action = 5;
			else if(rCmBtn.GetState() == STATE_CLICKED) action = 6;
			else if(rSvBtn.GetState() == STATE_CLICKED) action = 7;
			else if(sSubBtn.GetState() == STATE_CLICKED) action = 8;
			else if(ytTvRequested || ytRailFeedQuery[0] || ytAccountRequested || ytSearchRequested) action = 2;
			else
			{
				for(int p = 0; p < 4; p++)
				{
					u32 wd = userInput[p].wpad ? userInput[p].wpad->btns_d : 0;
					u16 pd = userInput[p].pad.btns_d;
					if((wd & WPAD_BUTTON_UP) || (pd & PAD_BUTTON_UP)) { action = 3; break; }
					if((wd & WPAD_BUTTON_DOWN) || (pd & PAD_BUTTON_DOWN)) { action = 4; break; }
					if((wd & WPAD_BUTTON_B) || (pd & PAD_BUTTON_B)) { action = 2; break; }
				}
			}
		}

		SuspendGui();
		mainWindow->Remove(&sw);
		ResumeGui();
		if(rLkIcon) delete rLkIcon;

		if(action == 1)
		{
			snprintf(outVid, outVidCap, "%s", shorts[idx].videoId);
			snprintf(outTitle, outTitleCap, "%s", shorts[idx].title);
			picked = true;
			break;
		}
		if(action == 2) break;
		if(action == 5) { ShowVideoLikeAction(shorts[idx].videoId); }
		if(action == 6) { ShowVideoCommentsDialog(shorts[idx].videoId, shorts[idx].title); }
		if(action == 7) {
			char werr[128] = {0};
			ShowAction("Saving to Watch Later...");
			bool wok = YouTubeOAuthAddToWatchLater(shorts[idx].videoId, werr, sizeof(werr));
			CancelAction();
			if(wok) InfoPrompt("Saved", "Added to Watch Later!");
			else ErrorPrompt(werr[0] ? werr : "Sign in to save.");
		}
		if(action == 8) {
			InfoPrompt("Subscribe", "Open the video's channel page to subscribe.");
		}
		if(action == 3)
		{
			if(idx > 0) idx--;
		}
		if(action == 4)
		{
			idx++;
			/* Infinite scroll: fetch fresh real <=60s Shorts before hitting the end */
			if(idx >= count - 2)
			{
				YTVideoCard more[12];
				ShowAction("Loading more Shorts...");
				int got = YouTubeSearchShortsMore(more, 12, nextSeed, seenIds, seenCount);
				CancelAction();
				nextSeed += 3;
				if(got == 0 && seenCount > 12)
				{
					/* Allow cycling fresh batches forever once pool is exhausted */
					seenCount = 0;
					got = YouTubeSearchShortsMore(more, 12, nextSeed, NULL, 0);
					nextSeed += 3;
				}
				if(got > 0)
				{
					for(int m = 0; m < got; m++)
					{
						if(count < MAX_SHORTS)
						{
							shorts[count++] = more[m];
						}
						else
						{
							/* Shift out oldest entries so memory stays flat forever */
							memmove(&shorts[0], &shorts[1], sizeof(YTVideoCard) * (MAX_SHORTS - 1));
							shorts[MAX_SHORTS - 1] = more[m];
							if(idx > 0) idx--;
						}
						if(seenCount < MAX_SHORTS)
							snprintf(seenIds[seenCount++], 32, "%s", more[m].videoId);
					}
				}
			}
			if(idx >= count) idx = count - 1;
		}
	}

	if(thumbImg) delete thumbImg;
	if(thumbData) delete thumbData;
	return picked;
}

static void ShowChannelBioDialog(const char *title, const char *desc)
{
	if(!title) title = "Channel";
	if(!desc || !desc[0]) desc = "No channel description.";

	/* Word-wrap into up to 48 lines respecting real newlines and escaped \n */
	static char lines[96][64];
	int lineCount = 0;
	const int maxCols = 54;
	const char *src = desc;
	while(*src && lineCount < 96)
	{
		int len = 0;
		int lastSpace = -1;
		while(*src && len < maxCols)
		{
			if(*src == '\n') { src++; break; }
			if(*src == '\r') { src++; continue; }
			if(src[0] == '\\' && src[1] == 'n') { src += 2; break; }
			char ch = *src++;
			if((unsigned char)ch < 32) ch = ' ';
			lines[lineCount][len] = ch;
			if(ch == ' ') lastSpace = len;
			len++;
		}
		if(len == maxCols && *src && *src != ' ' && *src != '\n' && lastSpace > 12)
		{
			int back = len - lastSpace - 1;
			src -= back;
			len = lastSpace;
		}
		lines[lineCount][len] = 0;
		lineCount++;
	}
	if(lineCount == 0) { strcpy(lines[0], "No channel description."); lineCount = 1; }

	const int visibleLines = 8;
	int maxScroll = (lineCount > visibleLines) ? (lineCount - visibleLines) : 0;
	int scroll = 0;
	while(!guiShutdown)
	{
		GuiWindow dlg(screenwidth, screenheight);
		GuiImage dim(4, 4, (GXColor){0, 0, 0, 195});
		dim.SetScaleX((float)screenwidth / 4.0f);
		dim.SetScaleY((float)screenheight / 4.0f);
		dlg.Append(&dim);

		GuiImage panel(4, 4, (GXColor){24, 24, 28, 255});
		panel.SetScaleX(510.0f / 4.0f);
		panel.SetScaleY(316.0f / 4.0f);
		panel.SetAlignment(ALIGN_CENTRE, ALIGN_MIDDLE);
		dlg.Append(&panel);

		GuiText hdr(title, 20, (GXColor){255, 255, 255, 255});
		hdr.SetAlignment(ALIGN_CENTRE, ALIGN_MIDDLE);
		hdr.SetPosition(0, -132);
		hdr.SetMaxWidth(450);
		dlg.Append(&hdr);

		GuiImage div(4, 4, (GXColor){70, 74, 86, 255});
		div.SetScaleX(476.0f / 4.0f);
		div.SetScaleY(1.0f / 4.0f);
		div.SetAlignment(ALIGN_CENTRE, ALIGN_MIDDLE);
		div.SetPosition(0, -106);
		dlg.Append(&div);

		GuiText *rowTxt[8] = {NULL};
		for(int i = 0; i < visibleLines && (scroll + i) < lineCount; i++)
		{
			rowTxt[i] = new GuiText(lines[scroll + i], 14, (GXColor){225, 228, 235, 255});
			rowTxt[i]->SetAlignment(ALIGN_LEFT, ALIGN_MIDDLE);
			rowTxt[i]->SetPosition((screenwidth - 510) / 2 + 22, -82 + i * 24);
			rowTxt[i]->SetMaxWidth(424);
			dlg.Append(rowTxt[i]);
		}

		/* Scrollbar track + thumb + Up/Down arrow buttons */
		GuiImage trackBg(4, 4, (GXColor){50, 52, 60, 255});
		trackBg.SetScaleX(10.0f / 4.0f);
		trackBg.SetScaleY(128.0f / 4.0f);
		trackBg.SetAlignment(ALIGN_RIGHT, ALIGN_MIDDLE);
		trackBg.SetPosition(-((screenwidth - 510) / 2 + 22), -2);
		dlg.Append(&trackBg);

		int thumbH = (maxScroll > 0) ? (128 * visibleLines / lineCount) : 128;
		if(thumbH < 22) thumbH = 22;
		int thumbTravel = 128 - thumbH;
		int thumbY = -66 + (thumbH / 2) + ((maxScroll > 0) ? (scroll * thumbTravel / maxScroll) : 0);
		GuiImage thumbImg(4, 4, (GXColor){185, 190, 200, 255});
		thumbImg.SetScaleX(10.0f / 4.0f);
		thumbImg.SetScaleY((float)thumbH / 4.0f);
		thumbImg.SetAlignment(ALIGN_RIGHT, ALIGN_MIDDLE);
		thumbImg.SetPosition(-((screenwidth - 510) / 2 + 22), thumbY);
		dlg.Append(&thumbImg);

		GuiImage arrowBg(4, 4, (GXColor){58, 62, 72, 255});
		arrowBg.SetScaleX(28.0f / 4.0f); arrowBg.SetScaleY(26.0f / 4.0f);
		GuiImage arrowBgO(4, 4, (GXColor){115, 122, 138, 255});
		arrowBgO.SetScaleX(28.0f / 4.0f); arrowBgO.SetScaleY(26.0f / 4.0f);
		GuiText upTxt("^", 15, (GXColor){255, 255, 255, 255});
		GuiButton upBtn(28, 26);
		upBtn.SetAlignment(ALIGN_RIGHT, ALIGN_MIDDLE);
		upBtn.SetPosition(-((screenwidth - 510) / 2 + 13), -84);
		upBtn.SetImage(&arrowBg); upBtn.SetImageOver(&arrowBgO);
		upBtn.SetLabel(&upTxt); upBtn.SetTrigger(trigA);
		if(maxScroll > 0) dlg.Append(&upBtn);

		GuiText dnTxt("v", 14, (GXColor){255, 255, 255, 255});
		GuiButton dnBtn(28, 26);
		dnBtn.SetAlignment(ALIGN_RIGHT, ALIGN_MIDDLE);
		dnBtn.SetPosition(-((screenwidth - 510) / 2 + 13), 80);
		dnBtn.SetImage(&arrowBg); dnBtn.SetImageOver(&arrowBgO);
		dnBtn.SetLabel(&dnTxt); dnBtn.SetTrigger(trigA);
		if(maxScroll > 0) dlg.Append(&dnBtn);

		GuiImage okBg(4, 4, (GXColor){200, 28, 28, 255});
		okBg.SetScaleX(132.0f / 4.0f); okBg.SetScaleY(34.0f / 4.0f);
		GuiImage okBgO(4, 4, (GXColor){235, 58, 58, 255});
		okBgO.SetScaleX(132.0f / 4.0f); okBgO.SetScaleY(34.0f / 4.0f);
		GuiText okTxt("Close (B)", 16, (GXColor){255, 255, 255, 255});
		GuiButton okBtn(132, 34);
		okBtn.SetAlignment(ALIGN_CENTRE, ALIGN_MIDDLE);
		okBtn.SetPosition(0, 126);
		okBtn.SetImage(&okBg); okBtn.SetImageOver(&okBgO);
		okBtn.SetLabel(&okTxt); okBtn.SetTrigger(trigA); okBtn.SetTrigger(trigB);
		dlg.Append(&okBtn);

		SuspendGui();
		mainWindow->Append(&dlg);
		ResumeGui();
		int act = 0;
		while(act == 0 && !guiShutdown)
		{
			usleep(THREAD_SLEEP);
			if(okBtn.GetState() == STATE_CLICKED) act = 1;
			else if(maxScroll > 0 && (upBtn.GetState() == STATE_CLICKED || (userInput[0].wpad->btns_d & WPAD_BUTTON_UP) || (userInput[0].pad.btns_d & PAD_BUTTON_UP))) act = 2;
			else if(maxScroll > 0 && (dnBtn.GetState() == STATE_CLICKED || (userInput[0].wpad->btns_d & WPAD_BUTTON_DOWN) || (userInput[0].pad.btns_d & PAD_BUTTON_DOWN))) act = 3;
		}
		SuspendGui();
		mainWindow->Remove(&dlg);
		ResumeGui();
		for(int i = 0; i < visibleLines; i++) if(rowTxt[i]) delete rowTxt[i];
		if(act == 1) break;
		if(act == 2 && scroll > 0) scroll--;
		if(act == 3 && scroll < maxScroll) scroll++;
	}
}

static void SetChromeVisible(bool vis)
{
	GuiElement *els[] = {
		tvBtn, searchBtn, accountBtn, accountNameTxt, uploadBtn,
		videosBtn, musicBtn, dvdBtn, onlineBtn, settingsBtn, logoBtn,
		railHomeBtn, railFireBtn, railShortsBtn, railMusicBtn, railGamingBtn, railLiveBtn, railPostsBtn,
		navDividerImg
	};
	for(size_t i = 0; i < sizeof(els) / sizeof(els[0]); i++)
	{
		if(!els[i]) continue;
		els[i]->SetVisible(vis);
		els[i]->SetState(vis ? STATE_DEFAULT : STATE_DISABLED);
	}
}

static void format_count_commas(const char *src, char *dst, size_t cap)
{
	if(!dst || cap == 0) return;
	dst[0] = 0;
	if(!src || !src[0]) { snprintf(dst, cap, "N/A"); return; }
	bool allDigits = true;
	size_t len = strlen(src);
	for(size_t i = 0; i < len; i++)
		if(src[i] < '0' || src[i] > '9') { allDigits = false; break; }
	if(!allDigits || len <= 3)
	{
		snprintf(dst, cap, "%s", src);
		return;
	}
	char tmp[64];
	size_t ti = 0;
	for(size_t i = 0; i < len && ti + 2 < sizeof(tmp); i++)
	{
		if(i > 0 && ((len - i) % 3) == 0) tmp[ti++] = ',';
		tmp[ti++] = src[i];
	}
	tmp[ti] = 0;
	snprintf(dst, cap, "%s", tmp);
}

static bool ShowForceSslAuthDialog()
{
	char code[16] = {0};
	char berr[128] = {0};
	ShowAction("Getting pairing code...");
	bool began = YouTubeForceSslBegin(code, sizeof(code), berr, sizeof(berr));
	CancelAction();
	if(!began)
	{
		ErrorPrompt(berr[0] ? berr : "Could not get a pairing code.");
		return false;
	}

	char authUrl[256];
	strcpy(authUrl, "https://oauth.wiitube.org");

	/* Build the dialog ONCE. Polling only updates the status line in place,
	 * so the screen no longer flashes every few seconds. */
	GuiWindow dlg(screenwidth, screenheight);
	GuiImage dim(4, 4, (GXColor){0, 0, 0, 210});
	dim.SetScaleX((float)screenwidth / 4.0f); dim.SetScaleY((float)screenheight / 4.0f);
	dlg.Append(&dim);

	GuiImage panel(4, 4, (GXColor){24, 24, 28, 255});
	panel.SetScaleX(560.0f / 4.0f); panel.SetScaleY(330.0f / 4.0f);
	panel.SetAlignment(ALIGN_CENTRE, ALIGN_MIDDLE);
	dlg.Append(&panel);

	GuiText hdr("Enable Direct Wii Commenting", 20, (GXColor){255, 255, 255, 255});
	hdr.SetAlignment(ALIGN_CENTRE, ALIGN_MIDDLE); hdr.SetPosition(0, -128);
	dlg.Append(&hdr);

	GuiText sub("1) On your phone or PC, open this link and sign in with Google:", 13, (GXColor){190, 200, 218, 255});
	sub.SetAlignment(ALIGN_CENTRE, ALIGN_MIDDLE); sub.SetPosition(0, -94);
	sub.SetMaxWidth(520);
	dlg.Append(&sub);

	GuiImage urlBox(4, 4, (GXColor){38, 42, 52, 255});
	urlBox.SetScaleX(530.0f / 4.0f); urlBox.SetScaleY(40.0f / 4.0f);
	urlBox.SetAlignment(ALIGN_CENTRE, ALIGN_MIDDLE); urlBox.SetPosition(0, -56);
	dlg.Append(&urlBox);

	GuiText urlTxt(authUrl, 12, (GXColor){145, 210, 255, 255});
	urlTxt.SetAlignment(ALIGN_CENTRE, ALIGN_MIDDLE); urlTxt.SetPosition(0, -56);
	urlTxt.SetWrap(true, 510);
	dlg.Append(&urlTxt);

	char codeLine[96];
	snprintf(codeLine, sizeof(codeLine), "Your code: %s   (valid 10 min)", code);
	GuiText codeTxt(codeLine, 14, (GXColor){255, 225, 130, 255});
	codeTxt.SetAlignment(ALIGN_CENTRE, ALIGN_MIDDLE); codeTxt.SetPosition(0, -14);
	dlg.Append(&codeTxt);

	GuiText note("Type the code on oauth.wiitube.org (not google.com/device).", 12, (GXColor){220, 160, 160, 255});
	note.SetAlignment(ALIGN_CENTRE, ALIGN_MIDDLE); note.SetPosition(0, 12);
	note.SetMaxWidth(520);
	dlg.Append(&note);

	GuiText stTxt("2) Waiting for sign-in...", 14, (GXColor){185, 225, 185, 255});
	stTxt.SetAlignment(ALIGN_CENTRE, ALIGN_MIDDLE); stTxt.SetPosition(0, 52);
	stTxt.SetMaxWidth(520);
	dlg.Append(&stTxt);

	GuiImage chkBg(4, 4, (GXColor){48, 86, 62, 255}); chkBg.SetScaleX(180.0f / 4.0f); chkBg.SetScaleY(36.0f / 4.0f);
	GuiImage chkBgO(4, 4, (GXColor){70, 130, 92, 255}); chkBgO.SetScaleX(180.0f / 4.0f); chkBgO.SetScaleY(36.0f / 4.0f);
	GuiText chkTxt("Check Now", 15, (GXColor){255, 255, 255, 255});
	GuiButton chkBtn(180, 36);
	chkBtn.SetAlignment(ALIGN_CENTRE, ALIGN_MIDDLE); chkBtn.SetPosition(-102, 112);
	chkBtn.SetImage(&chkBg); chkBtn.SetImageOver(&chkBgO); chkBtn.SetLabel(&chkTxt); chkBtn.SetTrigger(trigA);
	dlg.Append(&chkBtn);

	GuiImage cBg(4, 4, (GXColor){56, 58, 68, 255}); cBg.SetScaleX(180.0f / 4.0f); cBg.SetScaleY(36.0f / 4.0f);
	GuiImage cBgO(4, 4, (GXColor){90, 96, 112, 255}); cBgO.SetScaleX(180.0f / 4.0f); cBgO.SetScaleY(36.0f / 4.0f);
	GuiText cTxt("Cancel (B)", 15, (GXColor){255, 255, 255, 255});
	GuiButton cBtn(180, 36);
	cBtn.SetAlignment(ALIGN_CENTRE, ALIGN_MIDDLE); cBtn.SetPosition(102, 112);
	cBtn.SetImage(&cBg); cBtn.SetImageOver(&cBgO); cBtn.SetLabel(&cTxt); cBtn.SetTrigger(trigA); cBtn.SetTrigger(trigB);
	dlg.Append(&cBtn);

	SuspendGui();
	mainWindow->SetVisible(true);
	mainWindow->Append(&dlg);
	ResumeGui();

	bool connected = false;
	bool done = false;
	u64 lastPollMs = ticks_to_millisecs(gettime());
	int failStreak = 0;
	while(!done && !guiShutdown)
	{
		usleep(THREAD_SLEEP);
		bool doPoll = false;
		if(cBtn.GetState() == STATE_CLICKED) { done = true; break; }
		if(chkBtn.GetState() == STATE_CLICKED) { chkBtn.ResetState(); doPoll = true; }
		else if(ticks_to_millisecs(gettime()) - lastPollMs > 3000) doPoll = true;

		if(doPoll)
		{
			stTxt.SetText("Checking...");
			char perr[128] = {0};
			int res = YouTubePollForceSslToken(code, perr, sizeof(perr));
			lastPollMs = ticks_to_millisecs(gettime());
			if(res == 1) { connected = true; done = true; }
			else if(res == -2)
			{
				stTxt.SetText("Code expired. Close this and choose Enable Comments again.");
				lastPollMs = ticks_to_millisecs(gettime()) + 3600000ULL;
			}
			else if(res < 0)
			{
				failStreak++;
				char m[160];
				snprintf(m, sizeof(m), "%s (retrying...)", perr[0] ? perr : "Server unreachable");
				stTxt.SetText(m);
			}
			else
			{
				failStreak = 0;
				stTxt.SetText("2) Waiting for sign-in... (finish on your phone/PC)");
			}
		}
	}

	SuspendGui();
	mainWindow->Remove(&dlg);
	ResumeGui();

	if(connected)
		InfoPrompt("Comments Enabled!", "You can now post comments directly from your Wii.");
	return connected;
}

/* v1.1.1-beta1: Glossy RGBA color emoji icons (Apple-inspired custom art) */
static bool g_emojiInit = false;
static void InitEmojiIcons()
{
	if(g_emojiInit) return;
	g_emojiInit = true;
	g_emojiData[0] = new GuiImageData(emoji_laugh_png);
	g_emojiData[1] = new GuiImageData(emoji_fire_png);
	g_emojiData[2] = new GuiImageData(emoji_cry_png);
	g_emojiData[3] = new GuiImageData(emoji_heart_png);
	g_emojiData[4] = new GuiImageData(emoji_thumbsup_png);
	g_emojiData[5] = new GuiImageData(emoji_cool_png);
	g_emojiData[6] = new GuiImageData(emoji_hundred_png);
	g_emojiData[7] = new GuiImageData(emoji_sparkle_png);
}
static int MatchCommentEmojiIcon(const char *txt)
{
	if(!txt || !txt[0]) return -1;
	if(strstr(txt, "[laugh]") || strstr(txt, "\xF0\x9F\x98\x82") || strstr(txt, "\xF0\x9F\xA4\xA3")) return 0;
	if(strstr(txt, "[fire]")  || strstr(txt, "\xF0\x9F\x94\xA5")) return 1;
	if(strstr(txt, "[cry]")   || strstr(txt, "\xF0\x9F\x98\xAD")) return 2;
	if(strstr(txt, "<3")      || strstr(txt, "\xE2\x9D\xA4")) return 3;
	if(strstr(txt, "[+1]")    || strstr(txt, "\xF0\x9F\x91\x8D")) return 4;
	if(strstr(txt, "[cool]")  || strstr(txt, "\xF0\x9F\x98\x8E")) return 5;
	if(strstr(txt, "[100]")   || strstr(txt, "\xF0\x9F\x92\xAF")) return 6;
	if(strstr(txt, "[sparkle]") || strstr(txt, "\xE2\x9C\xA8") || strstr(txt, "[crown]")) return 7;
	return -1;
}
static bool g_wtLoopVideo = false;

static bool ShowCommentComposerDialog(char *outText, size_t outCap)
{
	if(!outText || outCap < 2) return false;
	char draft[240];
	snprintf(draft, sizeof(draft), "%s", outText);

	static const char *const quickReplies[6] = {
		"Great video!", "First!", "Love this!", "Subscribed!", "W!", "GG!"
	};
	InitEmojiIcons();
	static const char *const emojis[8] = {
		"\xF0\x9F\x98\x82", "\xF0\x9F\x94\xA5", "\xF0\x9F\x98\xAD", "\xE2\x9D\xA4\xEF\xB8\x8F",
		"\xF0\x9F\x91\x8D", "\xF0\x9F\x98\x8E", "\xF0\x9F\x92\xAF", "\xE2\x9C\xA8"
	};
	static const char *const emojiNames[8] = {
		"Laugh", "Fire", "Cry", "Heart", "Like", "Cool", "100", "Sparkle"
	};

	bool post = false;
	bool done = false;
	while(!done && !guiShutdown)
	{
		GuiWindow dlg(screenwidth, screenheight);
		GuiImage dim(4, 4, (GXColor){0, 0, 0, 200});
		dim.SetScaleX((float)screenwidth / 4.0f); dim.SetScaleY((float)screenheight / 4.0f);
		dlg.Append(&dim);

		GuiImage panel(4, 4, (GXColor){22, 24, 30, 255});
		panel.SetScaleX(560.0f / 4.0f); panel.SetScaleY(360.0f / 4.0f);
		panel.SetAlignment(ALIGN_CENTRE, ALIGN_MIDDLE);
		dlg.Append(&panel);

		GuiText hdr("Write Comment", 19, (GXColor){255, 255, 255, 255});
		hdr.SetAlignment(ALIGN_CENTRE, ALIGN_MIDDLE); hdr.SetPosition(0, -148);
		dlg.Append(&hdr);

		GuiImage box(4, 4, (GXColor){38, 42, 52, 255});
		box.SetScaleX(520.0f / 4.0f); box.SetScaleY(54.0f / 4.0f);
		box.SetAlignment(ALIGN_CENTRE, ALIGN_MIDDLE); box.SetPosition(0, -98);
		dlg.Append(&box);

		GuiText draftTxt(draft[0] ? draft : "(Tap Type Text, a Quick Reply, or an Emoji)", 14,
			draft[0] ? (GXColor){250, 250, 252, 255} : (GXColor){145, 152, 168, 255});
		draftTxt.SetAlignment(ALIGN_CENTRE, ALIGN_MIDDLE); draftTxt.SetPosition(0, -98);
		draftTxt.SetWrap(true, 496);
		dlg.Append(&draftTxt);

		GuiText qrLbl("Quick Replies:", 12, (GXColor){170, 185, 210, 255});
		qrLbl.SetAlignment(ALIGN_CENTRE, ALIGN_MIDDLE); qrLbl.SetPosition(-206, -54);
		dlg.Append(&qrLbl);

		GuiButton *qBtns[6]; GuiImage *qBgs[6]; GuiImage *qBgOs[6]; GuiText *qTxts[6];
		for(int i = 0; i < 6; i++)
		{
			int col = i % 3;
			int row = i / 3;
			qBgs[i] = new GuiImage(4, 4, (GXColor){44, 50, 62, 255}); qBgs[i]->SetScaleX(164.0f / 4.0f); qBgs[i]->SetScaleY(30.0f / 4.0f);
			qBgOs[i] = new GuiImage(4, 4, (GXColor){84, 94, 114, 255}); qBgOs[i]->SetScaleX(164.0f / 4.0f); qBgOs[i]->SetScaleY(30.0f / 4.0f);
			qTxts[i] = new GuiText(quickReplies[i], 13, (GXColor){245, 245, 248, 255});
			qBtns[i] = new GuiButton(164, 30);
			qBtns[i]->SetAlignment(ALIGN_CENTRE, ALIGN_MIDDLE);
			qBtns[i]->SetPosition((col - 1) * 176, -24 + row * 36);
			qBtns[i]->SetImage(qBgs[i]); qBtns[i]->SetImageOver(qBgOs[i]);
			qBtns[i]->SetLabel(qTxts[i]); qBtns[i]->SetTrigger(trigA);
			dlg.Append(qBtns[i]);
		}

		GuiText emLbl("Emojis:", 12, (GXColor){170, 185, 210, 255});
		emLbl.SetAlignment(ALIGN_CENTRE, ALIGN_MIDDLE); emLbl.SetPosition(-224, 38);
		dlg.Append(&emLbl);

		GuiButton *eBtns[8]; GuiImage *eBgs[8]; GuiImage *eBgOs[8]; GuiText *eTxts[8]; GuiImage *eIcons[8] = {NULL};
		for(int i = 0; i < 8; i++)
		{
			int col = i % 4;
			int row = i / 4;
			eBgs[i] = new GuiImage(4, 4, (GXColor){50, 44, 62, 255}); eBgs[i]->SetScaleX(120.0f / 4.0f); eBgs[i]->SetScaleY(28.0f / 4.0f);
			eBgOs[i] = new GuiImage(4, 4, (GXColor){96, 82, 120, 255}); eBgOs[i]->SetScaleX(120.0f / 4.0f); eBgOs[i]->SetScaleY(28.0f / 4.0f);
			eTxts[i] = new GuiText(emojiNames[i], 12, (GXColor){255, 240, 200, 255});
			eTxts[i]->SetPosition(12, 0);
			eBtns[i] = new GuiButton(120, 28);
			eBtns[i]->SetAlignment(ALIGN_CENTRE, ALIGN_MIDDLE);
			eBtns[i]->SetPosition(-192 + col * 128, 66 + row * 34);
			eBtns[i]->SetImage(eBgs[i]); eBtns[i]->SetImageOver(eBgOs[i]);
			eBtns[i]->SetLabel(eTxts[i]); eBtns[i]->SetTrigger(trigA);
			if(g_emojiData[i] && g_emojiData[i]->GetImage()) {
				eIcons[i] = new GuiImage(g_emojiData[i]);
				eIcons[i]->SetAlignment(ALIGN_LEFT, ALIGN_MIDDLE);
				eIcons[i]->SetPosition(10, 0);
				eIcons[i]->SetScale(20, 20);
				eBtns[i]->SetIcon(eIcons[i]);
			}
			dlg.Append(eBtns[i]);
		}

		GuiImage oskBg(4, 4, (GXColor){50, 62, 82, 255}); oskBg.SetScaleX(124.0f / 4.0f); oskBg.SetScaleY(34.0f / 4.0f);
		GuiImage oskBgO(4, 4, (GXColor){82, 102, 134, 255}); oskBgO.SetScaleX(124.0f / 4.0f); oskBgO.SetScaleY(34.0f / 4.0f);
		GuiText oskTxt("Type Text", 14, (GXColor){255, 255, 255, 255});
		GuiButton oskBtn(124, 34);
		oskBtn.SetAlignment(ALIGN_CENTRE, ALIGN_MIDDLE); oskBtn.SetPosition(-198, 146);
		oskBtn.SetImage(&oskBg); oskBtn.SetImageOver(&oskBgO); oskBtn.SetLabel(&oskTxt); oskBtn.SetTrigger(trigA);
		dlg.Append(&oskBtn);

		GuiImage clrBg(4, 4, (GXColor){68, 52, 52, 255}); clrBg.SetScaleX(100.0f / 4.0f); clrBg.SetScaleY(34.0f / 4.0f);
		GuiImage clrBgO(4, 4, (GXColor){110, 74, 74, 255}); clrBgO.SetScaleX(100.0f / 4.0f); clrBgO.SetScaleY(34.0f / 4.0f);
		GuiText clrTxt("Clear", 14, (GXColor){255, 255, 255, 255});
		GuiButton clrBtn(100, 34);
		clrBtn.SetAlignment(ALIGN_CENTRE, ALIGN_MIDDLE); clrBtn.SetPosition(-74, 146);
		clrBtn.SetImage(&clrBg); clrBtn.SetImageOver(&clrBgO); clrBtn.SetLabel(&clrTxt); clrBtn.SetTrigger(trigA);
		dlg.Append(&clrBtn);

		GuiImage postBg(4, 4, (GXColor){38, 106, 62, 255}); postBg.SetScaleX(148.0f / 4.0f); postBg.SetScaleY(34.0f / 4.0f);
		GuiImage postBgO(4, 4, (GXColor){56, 150, 88, 255}); postBgO.SetScaleX(148.0f / 4.0f); postBgO.SetScaleY(34.0f / 4.0f);
		GuiText postTxt("Post Comment", 14, (GXColor){255, 255, 255, 255});
		GuiButton postBtn(148, 34);
		postBtn.SetAlignment(ALIGN_CENTRE, ALIGN_MIDDLE); postBtn.SetPosition(62, 146);
		postBtn.SetImage(&postBg); postBtn.SetImageOver(&postBgO); postBtn.SetLabel(&postTxt); postBtn.SetTrigger(trigA);
		dlg.Append(&postBtn);

		GuiImage canBg(4, 4, (GXColor){52, 54, 64, 255}); canBg.SetScaleX(108.0f / 4.0f); canBg.SetScaleY(34.0f / 4.0f);
		GuiImage canBgO(4, 4, (GXColor){88, 92, 108, 255}); canBgO.SetScaleX(108.0f / 4.0f); canBgO.SetScaleY(34.0f / 4.0f);
		GuiText canTxt("Cancel", 14, (GXColor){255, 255, 255, 255});
		GuiButton canBtn(108, 34);
		canBtn.SetAlignment(ALIGN_CENTRE, ALIGN_MIDDLE); canBtn.SetPosition(202, 146);
		canBtn.SetImage(&canBg); canBtn.SetImageOver(&canBgO); canBtn.SetLabel(&canTxt); canBtn.SetTrigger(trigA); canBtn.SetTrigger(trigB);
		dlg.Append(&canBtn);

		SuspendGui();
		mainWindow->SetVisible(true);
		mainWindow->Append(&dlg);
		ResumeGui();

		int act = 0;
		while(act == 0 && !guiShutdown)
		{
			usleep(THREAD_SLEEP);
			if(canBtn.GetState() == STATE_CLICKED) act = 1;
			else if(oskBtn.GetState() == STATE_CLICKED) act = 2;
			else if(clrBtn.GetState() == STATE_CLICKED) act = 3;
			else if(postBtn.GetState() == STATE_CLICKED) act = 4;
			else
			{
				for(int i = 0; i < 6; i++)
					if(qBtns[i]->GetState() == STATE_CLICKED) { act = 10 + i; break; }
				if(act == 0)
					for(int i = 0; i < 8; i++)
						if(eBtns[i]->GetState() == STATE_CLICKED) { act = 20 + i; break; }
			}
		}

		SuspendGui();
		mainWindow->Remove(&dlg);
		ResumeGui();
		for(int i = 0; i < 6; i++) { delete qBtns[i]; delete qTxts[i]; delete qBgOs[i]; delete qBgs[i]; }
		for(int i = 0; i < 8; i++) { delete eBtns[i]; if(eIcons[i]) delete eIcons[i]; delete eTxts[i]; delete eBgOs[i]; delete eBgs[i]; }

		if(act == 1) done = true;
		else if(act == 2) OnScreenKeyboard(draft, sizeof(draft));
		else if(act == 3) draft[0] = 0;
		else if(act == 4)
		{
			if(draft[0]) { post = true; done = true; }
			else ErrorPrompt("Please enter a comment first.");
		}
		else if(act >= 10 && act < 16)
		{
			size_t cur = strlen(draft);
			if(cur > 0 && cur + 2 < sizeof(draft)) { draft[cur++] = ' '; draft[cur] = 0; }
			strncat(draft, quickReplies[act - 10], sizeof(draft) - strlen(draft) - 1);
		}
		else if(act >= 20 && act < 28)
		{
			size_t cur = strlen(draft);
			if(cur > 0 && cur + 2 < sizeof(draft)) { draft[cur++] = ' '; draft[cur] = 0; }
			strncat(draft, emojis[act - 20], sizeof(draft) - strlen(draft) - 1);
		}
	}

	if(post && draft[0])
	{
		snprintf(outText, outCap, "%s", draft);
		return true;
	}
	return false;
}

static void ShowVideoDescriptionDialog(const char *videoId, const char *fallbackTitle)
{
	if(!videoId || strlen(videoId) != 11) return;
	ShowAction("Loading description...");
	YTVideoDetails d;
	bool ok = YouTubeFetchVideoDetails(videoId, &d);
	CancelAction();
	if(!ok)
	{
		ErrorPrompt("Could not load video details.");
		return;
	}
	char viewsFmt[64], likesFmt[64];
	format_count_commas(d.views, viewsFmt, sizeof(viewsFmt));
	format_count_commas(d.likes, likesFmt, sizeof(likesFmt));

	char *body = (char *)malloc(1792);
	if(!body) return;
	snprintf(body, 1792, "Views: %s   |   Likes: %s\nLink: https://youtu.be/%s\n\n%s",
		viewsFmt, likesFmt, videoId,
		d.description[0] ? d.description : "(No description)");
	ShowChannelBioDialog(d.title[0] ? d.title : (fallbackTitle ? fallbackTitle : "Video"), body);
	free(body);
}

static void ShowCommentRepliesDialog(const YTComment *parent)
{
	if(!parent || !parent->commentId[0]) return;
	YTComment reps[12];
	int rcnt = YouTubeFetchCommentReplies(parent->commentId, reps, 12);
	int rScroll = 0;
	bool done = false;

	while(!done && !guiShutdown && controlledbygui == 0)
	{
		int paneW = screenwidth / 2;
		int paneX = screenwidth - paneW;

		GuiWindow dlg(screenwidth, screenheight);
		GuiImage paneBg(4, 4, (GXColor){16, 16, 20, 245});
		paneBg.SetScaleX((float)paneW / 4.0f); paneBg.SetScaleY((float)screenheight / 4.0f);
		paneBg.SetAlignment(ALIGN_LEFT, ALIGN_TOP); paneBg.SetPosition(paneX, 0);
		dlg.Append(&paneBg);

		GuiImage divLine(4, 4, (GXColor){75, 78, 90, 255});
		divLine.SetScaleX(2.0f / 4.0f); divLine.SetScaleY((float)screenheight / 4.0f);
		divLine.SetAlignment(ALIGN_LEFT, ALIGN_TOP); divLine.SetPosition(paneX, 0);
		dlg.Append(&divLine);

		char hdrStr[64];
		snprintf(hdrStr, sizeof(hdrStr), "Replies (%d)", rcnt);
		GuiText hdr(hdrStr, 15, (GXColor){255, 255, 255, 255});
		hdr.SetAlignment(ALIGN_LEFT, ALIGN_TOP); hdr.SetPosition(paneX + 10, 12);
		dlg.Append(&hdr);

		/* Sticky top Comment/Reply button (stays visible even when scrolled) */
		GuiImage topCBg(4, 4, (GXColor){44, 96, 168, 255}); topCBg.SetScaleX(76.0f / 4.0f); topCBg.SetScaleY(24.0f / 4.0f);
		GuiImage topCBgO(4, 4, (GXColor){68, 130, 210, 255}); topCBgO.SetScaleX(76.0f / 4.0f); topCBgO.SetScaleY(24.0f / 4.0f);
		GuiText topCTxt("+ Reply", 11, (GXColor){255, 255, 255, 255});
		GuiButton topCBtn(76, 24);
		topCBtn.SetAlignment(ALIGN_LEFT, ALIGN_TOP); topCBtn.SetPosition(paneX + paneW - 150, 10);
		topCBtn.SetImage(&topCBg); topCBtn.SetImageOver(&topCBgO); topCBtn.SetLabel(&topCTxt); topCBtn.SetTrigger(trigA);
		dlg.Append(&topCBtn);

		GuiImage refBg(4, 4, (GXColor){44, 58, 52, 255}); refBg.SetScaleX(28.0f / 4.0f); refBg.SetScaleY(24.0f / 4.0f);
		GuiImage refBgO(4, 4, (GXColor){70, 104, 88, 255}); refBgO.SetScaleX(28.0f / 4.0f); refBgO.SetScaleY(24.0f / 4.0f);
		GuiText refTxt("R", 12, (GXColor){255, 255, 255, 255});
		GuiButton refBtn(28, 24);
		refBtn.SetAlignment(ALIGN_LEFT, ALIGN_TOP); refBtn.SetPosition(paneX + paneW - 68, 10);
		refBtn.SetImage(&refBg); refBtn.SetImageOver(&refBgO); refBtn.SetLabel(&refTxt); refBtn.SetTrigger(trigA);
		dlg.Append(&refBtn);

		GuiImage xBg(4, 4, (GXColor){90, 36, 36, 255}); xBg.SetScaleX(28.0f / 4.0f); xBg.SetScaleY(24.0f / 4.0f);
		GuiImage xBgO(4, 4, (GXColor){160, 50, 50, 255}); xBgO.SetScaleX(28.0f / 4.0f); xBgO.SetScaleY(24.0f / 4.0f);
		GuiText xTxt("<", 13, (GXColor){255, 255, 255, 255});
		GuiButton xBtn(28, 24);
		xBtn.SetAlignment(ALIGN_LEFT, ALIGN_TOP); xBtn.SetPosition(paneX + paneW - 36, 10);
		xBtn.SetImage(&xBg); xBtn.SetImageOver(&xBgO); xBtn.SetLabel(&xTxt); xBtn.SetTrigger(trigA); xBtn.SetTrigger(trigB);
		dlg.Append(&xBtn);

		/* Pinned parent comment card */
		GuiImage parBg(4, 4, (GXColor){28, 32, 42, 255}); parBg.SetScaleX((float)(paneW - 18) / 4.0f); parBg.SetScaleY(58.0f / 4.0f);
		parBg.SetAlignment(ALIGN_LEFT, ALIGN_TOP); parBg.SetPosition(paneX + 9, 42);
		dlg.Append(&parBg);
		char parAt[80];
		const char *pRaw = parent->author[0] ? parent->author : "user";
		snprintf(parAt, sizeof(parAt), "%s%s", (pRaw[0] == '@') ? "" : "@", pRaw);
		GuiText parAut(parAt, 12, (GXColor){160, 195, 255, 255});
		parAut.SetAlignment(ALIGN_LEFT, ALIGN_TOP); parAut.SetPosition(paneX + 16, 46);
		dlg.Append(&parAut);
		GuiText parTxt(parent->text, 11, (GXColor){238, 238, 242, 255});
		parTxt.SetAlignment(ALIGN_LEFT, ALIGN_TOP); parTxt.SetPosition(paneX + 16, 62);
		parTxt.SetWrap(true, paneW - 34);
		dlg.Append(&parTxt);

		int y = 110;
		GuiText *rAut[5] = {NULL}; GuiText *rTxt[5] = {NULL};
		GuiButton *rRepBtn[5] = {NULL}; GuiImage *rRepBg[5] = {NULL}; GuiImage *rRepBgO[5] = {NULL}; GuiText *rRepTxt[5] = {NULL};
		int drawn = 0;
		if(rcnt <= 0)
		{
			rTxt[0] = new GuiText("No replies yet - tap + Reply above to start the thread!", 12, (GXColor){175, 180, 195, 255});
			rTxt[0]->SetAlignment(ALIGN_LEFT, ALIGN_TOP); rTxt[0]->SetPosition(paneX + 16, y + 12);
			rTxt[0]->SetWrap(true, paneW - 32);
			dlg.Append(rTxt[0]);
		}
		else
		{
			for(int i = rScroll; i < rcnt && drawn < 5 && y + 54 < screenheight - 40; i++)
			{
				char aBuf[80];
				const char *ra = reps[i].author[0] ? reps[i].author : "user";
				snprintf(aBuf, sizeof(aBuf), "%s%s", (ra[0] == '@') ? "" : "@", ra);
				rAut[drawn] = new GuiText(aBuf, 11, (GXColor){150, 210, 255, 255});
				rAut[drawn]->SetAlignment(ALIGN_LEFT, ALIGN_TOP); rAut[drawn]->SetPosition(paneX + 20, y);
				dlg.Append(rAut[drawn]);

				rTxt[drawn] = new GuiText(reps[i].text, 11, (GXColor){236, 236, 242, 255});
				rTxt[drawn]->SetAlignment(ALIGN_LEFT, ALIGN_TOP); rTxt[drawn]->SetPosition(paneX + 20, y + 14);
				rTxt[drawn]->SetWrap(true, paneW - 34);
				dlg.Append(rTxt[drawn]);

				int lines = (int)(strlen(reps[i].text) / 34) + 1;
				if(lines > 3) lines = 3;
				int ry = y + 16 + lines * 14;
				rRepBg[drawn] = new GuiImage(4, 4, (GXColor){42, 56, 78, 255}); rRepBg[drawn]->SetScaleX(64.0f / 4.0f); rRepBg[drawn]->SetScaleY(18.0f / 4.0f);
				rRepBgO[drawn] = new GuiImage(4, 4, (GXColor){74, 102, 142, 255}); rRepBgO[drawn]->SetScaleX(64.0f / 4.0f); rRepBgO[drawn]->SetScaleY(18.0f / 4.0f);
				rRepTxt[drawn] = new GuiText("Reply", 10, (GXColor){225, 238, 255, 255});
				rRepBtn[drawn] = new GuiButton(64, 18);
				rRepBtn[drawn]->SetAlignment(ALIGN_LEFT, ALIGN_TOP); rRepBtn[drawn]->SetPosition(paneX + 20, ry);
				rRepBtn[drawn]->SetImage(rRepBg[drawn]); rRepBtn[drawn]->SetImageOver(rRepBgO[drawn]);
				rRepBtn[drawn]->SetLabel(rRepTxt[drawn]); rRepBtn[drawn]->SetTrigger(trigA);
				dlg.Append(rRepBtn[drawn]);

				y = ry + 26;
				drawn++;
			}
		}

		GuiImage upBg(4, 4, (GXColor){44, 48, 58, 255}); upBg.SetScaleX(90.0f / 4.0f); upBg.SetScaleY(26.0f / 4.0f);
		GuiImage upBgO(4, 4, (GXColor){84, 92, 110, 255}); upBgO.SetScaleX(90.0f / 4.0f); upBgO.SetScaleY(26.0f / 4.0f);
		GuiText upTxt("^ Up", 11, (GXColor){255, 255, 255, 255});
		GuiButton upBtn(90, 26); upBtn.SetAlignment(ALIGN_LEFT, ALIGN_TOP); upBtn.SetPosition(paneX + 14, screenheight - 34);
		upBtn.SetImage(&upBg); upBtn.SetImageOver(&upBgO); upBtn.SetLabel(&upTxt); upBtn.SetTrigger(trigA); upBtn.SetTrigger(trigUp);
		dlg.Append(&upBtn);

		GuiImage dnBg(4, 4, (GXColor){44, 48, 58, 255}); dnBg.SetScaleX(90.0f / 4.0f); dnBg.SetScaleY(26.0f / 4.0f);
		GuiImage dnBgO(4, 4, (GXColor){84, 92, 110, 255}); dnBgO.SetScaleX(90.0f / 4.0f); dnBgO.SetScaleY(26.0f / 4.0f);
		GuiText dnTxt("v Down", 11, (GXColor){255, 255, 255, 255});
		GuiButton dnBtn(90, 26); dnBtn.SetAlignment(ALIGN_LEFT, ALIGN_TOP); dnBtn.SetPosition(paneX + paneW - 104, screenheight - 34);
		dnBtn.SetImage(&dnBg); dnBtn.SetImageOver(&dnBgO); dnBtn.SetLabel(&dnTxt); dnBtn.SetTrigger(trigA); dnBtn.SetTrigger(trigDown);
		dlg.Append(&dnBtn);

		SuspendGui(); mainWindow->SetVisible(true); mainWindow->Append(&dlg); ResumeGui();
		int act = 0; int targetReply = -1;
		while(act == 0 && !guiShutdown && controlledbygui == 0)
		{
			usleep(THREAD_SLEEP);
			for(int wp = 0; wp < 4 && act == 0; wp++) {
				u32 wd = userInput[wp].wpad ? userInput[wp].wpad->btns_d : 0;
				if(wd & WPAD_BUTTON_DOWN) act = 3;
				else if(wd & WPAD_BUTTON_UP) act = 2;
			}
			if(act != 0) ;
			else if(xBtn.GetState() == STATE_CLICKED) act = 1;
			else if(topCBtn.GetState() == STATE_CLICKED) act = 2;
			else if(refBtn.GetState() == STATE_CLICKED) act = 3;
			else if(upBtn.GetState() == STATE_CLICKED) act = 4;
			else if(dnBtn.GetState() == STATE_CLICKED) act = 5;
			else for(int i = 0; i < drawn; i++) if(rRepBtn[i] && rRepBtn[i]->GetState() == STATE_CLICKED) { act = 6; targetReply = rScroll + i; break; }
		}
		SuspendGui(); mainWindow->Remove(&dlg); ResumeGui();
		for(int i = 0; i < 5; i++)
		{
			if(rAut[i]) delete rAut[i];
			if(rTxt[i]) delete rTxt[i];
			if(rRepBtn[i]) delete rRepBtn[i];
			if(rRepTxt[i]) delete rRepTxt[i];
			if(rRepBgO[i]) delete rRepBgO[i];
			if(rRepBg[i]) delete rRepBg[i];
		}

		if(act == 1) done = true;
		else if(act == 3) rcnt = YouTubeFetchCommentReplies(parent->commentId, reps, 12);
		else if(act == 4) { if(rScroll > 0) rScroll--; }
		else if(act == 5) { if(rScroll + 1 < rcnt) rScroll++; }
		else if(act == 2 || act == 6)
		{
			if(!YouTubeCommentAuthReady())
			{
				if(WindowPrompt("Sign In", "Enable commenting on this Wii now? (one-time pairing code)", "Yes", "No") == 1)
					ShowForceSslAuthDialog();
			}
			else
			{
				char draft[240] = {0};
				const char *mentionAuthor = (act == 6 && targetReply >= 0 && targetReply < rcnt) ? reps[targetReply].author : parent->author;
				if(mentionAuthor && mentionAuthor[0])
					snprintf(draft, sizeof(draft), "%s%s ", (mentionAuthor[0] == '@') ? "" : "@", mentionAuthor);
				if(ShowCommentComposerDialog(draft, sizeof(draft)) && draft[0])
				{
					char perr[128] = {0};
					ShowAction("Posting reply...");
					bool ok = YouTubeOAuthReplyComment(parent->commentId, draft, perr, sizeof(perr));
					CancelAction();
					if(ok) { InfoPrompt("Reply Posted", "Your reply is live on YouTube!"); rcnt = YouTubeFetchCommentReplies(parent->commentId, reps, 12); }
					else ErrorPrompt(perr[0] ? perr : "Could not post reply.");
				}
			}
		}
	}
}

static void ShowVideoCommentsDialog(const char *videoId, const char *title)
{
	if(!videoId || strlen(videoId) != 11) return;
	const int MAX_CM = 60;
	YTComment *cm = (YTComment *)calloc(MAX_CM, sizeof(YTComment));
	if(!cm) return;
	char err[128] = {0};
	ShowAction("Loading comments...");
	int cnt = YouTubeFetchComments(videoId, cm, MAX_CM, err, sizeof(err));
	CancelAction();

	GuiImageData *pfpData[60] = {NULL};
	for(int i = 0; i < cnt && i < 15; i++)
	{
		if(cm[i].authorAvatarUrl[0])
		{
			u8 *buf = (u8 *)mem2_malloc(32768, MEM2_OTHER);
			if(buf)
			{
				u32 got = http_request(cm[i].authorAvatarUrl, NULL, (char *)buf, 32768, true);
				if(got > 128) pfpData[i] = new GuiImageData(buf, (int)got, GX_TF_RGBA8);
				mem2_free(buf, MEM2_OTHER);
			}
		}
	}

	int scrollIdx = 0;
	bool liveChatMode = false;
	u64 lastPollMs = ticks_to_millisecs(gettime());
	bool done = false;

	while(!done && !guiShutdown && controlledbygui == 0)
	{
		int paneW = screenwidth / 2;
		int paneX = screenwidth - paneW;

		GuiWindow dlg(screenwidth, screenheight);
		GuiImage paneBg(4, 4, (GXColor){16, 16, 20, 238});
		paneBg.SetScaleX((float)paneW / 4.0f);
		paneBg.SetScaleY((float)screenheight / 4.0f);
		paneBg.SetAlignment(ALIGN_LEFT, ALIGN_TOP);
		paneBg.SetPosition(paneX, 0);
		dlg.Append(&paneBg);

		GuiImage divLine(4, 4, (GXColor){75, 78, 90, 255});
		divLine.SetScaleX(2.0f / 4.0f);
		divLine.SetScaleY((float)screenheight / 4.0f);
		divLine.SetAlignment(ALIGN_LEFT, ALIGN_TOP);
		divLine.SetPosition(paneX, 0);
		dlg.Append(&divLine);

		char hdrStr[64];
		if(cnt > 0) snprintf(hdrStr, sizeof(hdrStr), liveChatMode ? "Chat %d/%d" : "Comments %d/%d", scrollIdx + 1, cnt);
		else snprintf(hdrStr, sizeof(hdrStr), liveChatMode ? "Live Chat (0)" : "Comments (0)");
		GuiText hdr(hdrStr, 16, (GXColor){255, 255, 255, 255});
		hdr.SetAlignment(ALIGN_LEFT, ALIGN_TOP);
		hdr.SetPosition(paneX + 10, 12);
		dlg.Append(&hdr);

		/* Sticky Comment button at top (always visible even when scrolling) */
		GuiImage stickyCBg(4, 4, (GXColor){44, 96, 168, 255}); stickyCBg.SetScaleX(58.0f / 4.0f); stickyCBg.SetScaleY(24.0f / 4.0f);
		GuiImage stickyCBgO(4, 4, (GXColor){68, 130, 210, 255}); stickyCBgO.SetScaleX(58.0f / 4.0f); stickyCBgO.SetScaleY(24.0f / 4.0f);
		GuiText stickyCTxt("+Post", 10, (GXColor){255, 255, 255, 255});
		GuiButton stickyCBtn(58, 24);
		stickyCBtn.SetAlignment(ALIGN_LEFT, ALIGN_TOP); stickyCBtn.SetPosition(paneX + paneW - 222, 10);
		stickyCBtn.SetImage(&stickyCBg); stickyCBtn.SetImageOver(&stickyCBgO); stickyCBtn.SetLabel(&stickyCTxt); stickyCBtn.SetTrigger(trigA);
		dlg.Append(&stickyCBtn);

		GuiImage topBg(4, 4, (GXColor){44, 48, 58, 255}); topBg.SetScaleX(26.0f / 4.0f); topBg.SetScaleY(24.0f / 4.0f);
		GuiImage topBgO(4, 4, (GXColor){86, 92, 108, 255}); topBgO.SetScaleX(26.0f / 4.0f); topBgO.SetScaleY(24.0f / 4.0f);
		GuiText topTxt("<<", 11, (GXColor){255, 255, 255, 255});
		GuiButton topBtn(26, 24);
		topBtn.SetAlignment(ALIGN_LEFT, ALIGN_TOP); topBtn.SetPosition(paneX + paneW - 160, 10);
		topBtn.SetImage(&topBg); topBtn.SetImageOver(&topBgO); topBtn.SetLabel(&topTxt); topBtn.SetTrigger(trigA);
		dlg.Append(&topBtn);

		GuiImage refBg(4, 4, (GXColor){44, 58, 52, 255}); refBg.SetScaleX(26.0f / 4.0f); refBg.SetScaleY(24.0f / 4.0f);
		GuiImage refBgO(4, 4, (GXColor){70, 104, 88, 255}); refBgO.SetScaleX(26.0f / 4.0f); refBgO.SetScaleY(24.0f / 4.0f);
		GuiText refTxt("R", 12, (GXColor){255, 255, 255, 255});
		GuiButton refBtn(26, 24);
		refBtn.SetAlignment(ALIGN_LEFT, ALIGN_TOP); refBtn.SetPosition(paneX + paneW - 130, 10);
		refBtn.SetImage(&refBg); refBtn.SetImageOver(&refBgO); refBtn.SetLabel(&refTxt); refBtn.SetTrigger(trigA);
		dlg.Append(&refBtn);

		GuiImage upBg(4, 4, (GXColor){48, 52, 62, 255}); upBg.SetScaleX(26.0f / 4.0f); upBg.SetScaleY(24.0f / 4.0f);
		GuiImage upBgO(4, 4, (GXColor){90, 96, 112, 255}); upBgO.SetScaleX(26.0f / 4.0f); upBgO.SetScaleY(24.0f / 4.0f);
		GuiText upTxt("^", 14, (GXColor){255, 255, 255, 255});
		GuiButton upBtn(26, 24);
		upBtn.SetAlignment(ALIGN_LEFT, ALIGN_TOP); upBtn.SetPosition(paneX + paneW - 100, 10);
		upBtn.SetImage(&upBg); upBtn.SetImageOver(&upBgO); upBtn.SetLabel(&upTxt); upBtn.SetTrigger(trigA); upBtn.SetTrigger(trigUp); upBtn.SetTrigger(trigMinus);
		dlg.Append(&upBtn);

		GuiImage dnBg(4, 4, (GXColor){48, 52, 62, 255}); dnBg.SetScaleX(26.0f / 4.0f); dnBg.SetScaleY(24.0f / 4.0f);
		GuiImage dnBgO(4, 4, (GXColor){90, 96, 112, 255}); dnBgO.SetScaleX(26.0f / 4.0f); dnBgO.SetScaleY(24.0f / 4.0f);
		GuiText dnTxt("v", 14, (GXColor){255, 255, 255, 255});
		GuiButton dnBtn(26, 24);
		dnBtn.SetAlignment(ALIGN_LEFT, ALIGN_TOP); dnBtn.SetPosition(paneX + paneW - 70, 10);
		dnBtn.SetImage(&dnBg); dnBtn.SetImageOver(&dnBgO); dnBtn.SetLabel(&dnTxt); dnBtn.SetTrigger(trigA); dnBtn.SetTrigger(trigDown); dnBtn.SetTrigger(trigPlus);
		dlg.Append(&dnBtn);

		GuiImage xBg(4, 4, (GXColor){90, 36, 36, 255}); xBg.SetScaleX(28.0f / 4.0f); xBg.SetScaleY(24.0f / 4.0f);
		GuiImage xBgO(4, 4, (GXColor){160, 50, 50, 255}); xBgO.SetScaleX(28.0f / 4.0f); xBgO.SetScaleY(24.0f / 4.0f);
		GuiText xTxt("X", 13, (GXColor){255, 255, 255, 255});
		GuiButton xBtn(28, 24);
		xBtn.SetAlignment(ALIGN_LEFT, ALIGN_TOP); xBtn.SetPosition(paneX + paneW - 38, 10);
		xBtn.SetImage(&xBg); xBtn.SetImageOver(&xBgO); xBtn.SetLabel(&xTxt); xBtn.SetTrigger(trigA); xBtn.SetTrigger(trigB);
		dlg.Append(&xBtn);

		GuiImage *pfpImgs[6] = {NULL};
		GuiText *authorTxts[6] = {NULL};
		GuiText *bodyTxts[6] = {NULL};
		GuiButton *repBtns[6] = {NULL}; GuiImage *repBgs[6] = {NULL}; GuiImage *repBgOs[6] = {NULL}; GuiText *repTxts[6] = {NULL};
		GuiButton *moreBtns[6] = {NULL}; GuiImage *moreBgs[6] = {NULL}; GuiImage *moreBgOs[6] = {NULL}; GuiText *moreTxts[6] = {NULL};
		GuiImage *cmEmojiImgs[6] = {NULL};
		GuiButton *lkCmBtns[6] = {NULL}; GuiImage *lkCmBgs[6] = {NULL}; GuiImage *lkCmBgOs[6] = {NULL}; GuiText *lkCmTxts[6] = {NULL};
		static bool s_cmLiked[60] = {false};
		static bool s_cmHearted[60] = {false};
		GuiButton *htCmBtns[6] = {NULL}; GuiImage *htCmBgs[6] = {NULL}; GuiImage *htCmBgOs[6] = {NULL}; GuiImage *htCmIcons[6] = {NULL};
		InitEmojiIcons();
		int cmIdxMap[6] = {0,0,0,0,0,0};
		const YTChannelInfo *myCh = YouTubeOAuthGetChannel();
		int y = 44;
		int maxBottom = screenheight - 54;
		int drawn = 0;

		if(cnt <= 0)
		{
			bodyTxts[0] = new GuiText(err[0] ? err : "No comments yet.", 13, (GXColor){185, 190, 200, 255});
			bodyTxts[0]->SetAlignment(ALIGN_LEFT, ALIGN_TOP);
			bodyTxts[0]->SetPosition(paneX + 12, y + 10);
			bodyTxts[0]->SetMaxWidth(paneW - 24);
			bodyTxts[0]->SetWrap(true, paneW - 24);
			dlg.Append(bodyTxts[0]);
			drawn = 1;
		}
		else
		{
			for(int i = scrollIdx; i < cnt && drawn < 6 && y + 36 < maxBottom; i++)
			{
				int textX = paneX + 12;
				if(pfpData[i] && pfpData[i]->GetWidth() > 0 && pfpData[i]->GetHeight() > 0)
				{
					pfpImgs[drawn] = new GuiImage(pfpData[i]);
					pfpImgs[drawn]->SetAlignment(ALIGN_LEFT, ALIGN_TOP);
					pfpImgs[drawn]->SetPosition(paneX + 10, y + 2);
					pfpImgs[drawn]->SetScale(20, 20);
					dlg.Append(pfpImgs[drawn]);
					textX = paneX + 36;
				}
				char atLine[96];
				const char *rawAuthor = cm[i].author[0] ? cm[i].author : "user";
				const char *atPrefix = (rawAuthor[0] == '@') ? "" : "@";
				if(cm[i].likes[0] && strcmp(cm[i].likes, "0") != 0)
					snprintf(atLine, sizeof(atLine), "%s%s  [+1 %s]", atPrefix, rawAuthor, cm[i].likes);
				else
					snprintf(atLine, sizeof(atLine), "%s%s", atPrefix, rawAuthor);
				authorTxts[drawn] = new GuiText(atLine, 12, (GXColor){160, 195, 255, 255});
				authorTxts[drawn]->SetAlignment(ALIGN_LEFT, ALIGN_TOP);
				authorTxts[drawn]->SetPosition(textX, y);
				authorTxts[drawn]->SetMaxWidth(paneW - (textX - paneX) - 10);
				dlg.Append(authorTxts[drawn]);

				bodyTxts[drawn] = new GuiText(cm[i].text, 12, (GXColor){238, 238, 242, 255});
				bodyTxts[drawn]->SetAlignment(ALIGN_LEFT, ALIGN_TOP);
				bodyTxts[drawn]->SetPosition(textX, y + 16);
				bodyTxts[drawn]->SetWrap(true, paneW - (textX - paneX) - 12);
				dlg.Append(bodyTxts[drawn]);

				cmIdxMap[drawn] = i;
				/* Top-right ... button for owned comments (Edit / Delete) */
				bool isMine = false;
				if(myCh && (myCh->channelId[0] || myCh->title[0] || myCh->customUrl[0]))
				{
					if(myCh->channelId[0] && cm[i].authorId[0] && strcmp(cm[i].authorId, myCh->channelId) == 0)
						isMine = true;
					else if(cm[i].author[0])
					{
						const char *a1 = (cm[i].author[0] == '@') ? cm[i].author + 1 : cm[i].author;
						if(myCh->customUrl[0])
						{
							const char *c2 = (myCh->customUrl[0] == '@') ? myCh->customUrl + 1 : myCh->customUrl;
							if(strcasecmp(a1, c2) == 0) isMine = true;
						}
						if(!isMine && myCh->title[0])
						{
							const char *t2 = (myCh->title[0] == '@') ? myCh->title + 1 : myCh->title;
							if(strcasecmp(a1, t2) == 0) isMine = true;
						}
					}
				}
				if(isMine)
				{
					moreBgs[drawn] = new GuiImage(4, 4, (GXColor){48, 52, 64, 255}); moreBgs[drawn]->SetScaleX(28.0f / 4.0f); moreBgs[drawn]->SetScaleY(16.0f / 4.0f);
					moreBgOs[drawn] = new GuiImage(4, 4, (GXColor){90, 98, 120, 255}); moreBgOs[drawn]->SetScaleX(28.0f / 4.0f); moreBgOs[drawn]->SetScaleY(16.0f / 4.0f);
					moreTxts[drawn] = new GuiText("...", 11, (GXColor){235, 238, 245, 255});
					moreBtns[drawn] = new GuiButton(28, 16);
					moreBtns[drawn]->SetAlignment(ALIGN_LEFT, ALIGN_TOP); moreBtns[drawn]->SetPosition(paneX + paneW - 38, y);
					moreBtns[drawn]->SetImage(moreBgs[drawn]); moreBtns[drawn]->SetImageOver(moreBgOs[drawn]);
					moreBtns[drawn]->SetLabel(moreTxts[drawn]); moreBtns[drawn]->SetTrigger(trigA);
					dlg.Append(moreBtns[drawn]);
				}

				int approxLines = (int)(strlen(cm[i].text) / 30) + 1;
				if(approxLines > 4) approxLines = 4;
				int ry = y + 18 + approxLines * 14;
				/* Reply button under every comment */
				repBgs[drawn] = new GuiImage(4, 4, (GXColor){40, 56, 78, 255}); repBgs[drawn]->SetScaleX(62.0f / 4.0f); repBgs[drawn]->SetScaleY(18.0f / 4.0f);
				repBgOs[drawn] = new GuiImage(4, 4, (GXColor){74, 102, 142, 255}); repBgOs[drawn]->SetScaleX(62.0f / 4.0f); repBgOs[drawn]->SetScaleY(18.0f / 4.0f);
				repTxts[drawn] = new GuiText("Reply", 10, (GXColor){225, 238, 255, 255});
				repBtns[drawn] = new GuiButton(62, 18);
				repBtns[drawn]->SetAlignment(ALIGN_LEFT, ALIGN_TOP); repBtns[drawn]->SetPosition(textX, ry);
				repBtns[drawn]->SetImage(repBgs[drawn]); repBtns[drawn]->SetImageOver(repBgOs[drawn]);
				repBtns[drawn]->SetLabel(repTxts[drawn]); repBtns[drawn]->SetTrigger(trigA);
				dlg.Append(repBtns[drawn]);

				bool isLk = (i >= 0 && i < 60 && s_cmLiked[i]);
				lkCmBgs[drawn] = new GuiImage(4, 4, isLk ? (GXColor){38, 128, 72, 255} : (GXColor){44, 48, 58, 255}); lkCmBgs[drawn]->SetScaleX(44.0f / 4.0f); lkCmBgs[drawn]->SetScaleY(18.0f / 4.0f);
				lkCmBgOs[drawn] = new GuiImage(4, 4, (GXColor){64, 152, 96, 255}); lkCmBgOs[drawn]->SetScaleX(44.0f / 4.0f); lkCmBgOs[drawn]->SetScaleY(18.0f / 4.0f);
				lkCmTxts[drawn] = new GuiText(isLk ? "Liked" : "Like", 10, (GXColor){230, 245, 235, 255});
				lkCmBtns[drawn] = new GuiButton(44, 18);
				lkCmBtns[drawn]->SetAlignment(ALIGN_LEFT, ALIGN_TOP); lkCmBtns[drawn]->SetPosition(textX + 68, ry);
				lkCmBtns[drawn]->SetImage(lkCmBgs[drawn]); lkCmBtns[drawn]->SetImageOver(lkCmBgOs[drawn]);
				lkCmBtns[drawn]->SetLabel(lkCmTxts[drawn]); lkCmBtns[drawn]->SetTrigger(trigA);
				dlg.Append(lkCmBtns[drawn]);
				bool isHt = (i >= 0 && i < 60 && s_cmHearted[i]);
				if(YouTubeOAuthIsSignedIn() || isHt)
				{
					htCmBgs[drawn] = new GuiImage(4, 4, isHt ? (GXColor){168, 36, 56, 255} : (GXColor){44, 48, 58, 255}); htCmBgs[drawn]->SetScaleX(28.0f / 4.0f); htCmBgs[drawn]->SetScaleY(18.0f / 4.0f);
					htCmBgOs[drawn] = new GuiImage(4, 4, (GXColor){210, 56, 76, 255}); htCmBgOs[drawn]->SetScaleX(28.0f / 4.0f); htCmBgOs[drawn]->SetScaleY(18.0f / 4.0f);
					htCmBtns[drawn] = new GuiButton(28, 18);
					htCmBtns[drawn]->SetAlignment(ALIGN_LEFT, ALIGN_TOP); htCmBtns[drawn]->SetPosition(textX + 118, ry);
					htCmBtns[drawn]->SetImage(htCmBgs[drawn]); htCmBtns[drawn]->SetImageOver(htCmBgOs[drawn]);
					if(g_emojiData[3] && g_emojiData[3]->GetImage()) {
						htCmIcons[drawn] = new GuiImage(g_emojiData[3]);
						htCmIcons[drawn]->SetAlignment(ALIGN_CENTRE, ALIGN_MIDDLE);
						htCmIcons[drawn]->SetScale(14, 14);
						htCmBtns[drawn]->SetIcon(htCmIcons[drawn]);
					}
					htCmBtns[drawn]->SetTrigger(trigA);
					dlg.Append(htCmBtns[drawn]);
				}
				int emi = MatchCommentEmojiIcon(cm[i].text);
				if(emi >= 0 && g_emojiData[emi] && g_emojiData[emi]->GetImage())
				{
					cmEmojiImgs[drawn] = new GuiImage(g_emojiData[emi]);
					cmEmojiImgs[drawn]->SetAlignment(ALIGN_LEFT, ALIGN_TOP);
					cmEmojiImgs[drawn]->SetPosition(textX + 152, ry + 1);
					cmEmojiImgs[drawn]->SetScale(16, 16);
					dlg.Append(cmEmojiImgs[drawn]);
				}

				y = ry + 26;
				drawn++;
			}
		}

		int bw4 = (paneW - 38) / 4;
		GuiImage cbBg(4, 4, (GXColor){56, 62, 78, 255}); cbBg.SetScaleX((float)bw4 / 4.0f); cbBg.SetScaleY(34.0f / 4.0f);
		GuiImage cbBgO(4, 4, (GXColor){90, 100, 125, 255}); cbBgO.SetScaleX((float)bw4 / 4.0f); cbBgO.SetScaleY(34.0f / 4.0f);
		GuiText cbTxt("New", 12, (GXColor){255, 255, 255, 255});
		GuiButton cbBtn(bw4, 34);
		cbBtn.SetAlignment(ALIGN_LEFT, ALIGN_TOP); cbBtn.SetPosition(paneX + 8, screenheight - 44);
		cbBtn.SetImage(&cbBg); cbBtn.SetImageOver(&cbBgO); cbBtn.SetLabel(&cbTxt); cbBtn.SetTrigger(trigA);
		dlg.Append(&cbBtn);

		GuiImage rpBg(4, 4, (GXColor){44, 62, 82, 255}); rpBg.SetScaleX((float)bw4 / 4.0f); rpBg.SetScaleY(34.0f / 4.0f);
		GuiImage rpBgO(4, 4, (GXColor){72, 102, 134, 255}); rpBgO.SetScaleX((float)bw4 / 4.0f); rpBgO.SetScaleY(34.0f / 4.0f);
		GuiText rpTxt("Reply", 12, (GXColor){255, 255, 255, 255});
		GuiButton rpBtn(bw4, 34);
		rpBtn.SetAlignment(ALIGN_LEFT, ALIGN_TOP); rpBtn.SetPosition(paneX + 14 + bw4, screenheight - 44);
		rpBtn.SetImage(&rpBg); rpBtn.SetImageOver(&rpBgO); rpBtn.SetLabel(&rpTxt); rpBtn.SetTrigger(trigA);
		dlg.Append(&rpBtn);

		GuiImage edBg(4, 4, (GXColor){64, 54, 82, 255}); edBg.SetScaleX((float)bw4 / 4.0f); edBg.SetScaleY(34.0f / 4.0f);
		GuiImage edBgO(4, 4, (GXColor){100, 84, 130, 255}); edBgO.SetScaleX((float)bw4 / 4.0f); edBgO.SetScaleY(34.0f / 4.0f);
		GuiText edTxt("Edit", 12, (GXColor){255, 255, 255, 255});
		GuiButton edBtn(bw4, 34);
		edBtn.SetAlignment(ALIGN_LEFT, ALIGN_TOP); edBtn.SetPosition(paneX + 20 + bw4 * 2, screenheight - 44);
		edBtn.SetImage(&edBg); edBtn.SetImageOver(&edBgO); edBtn.SetLabel(&edTxt); edBtn.SetTrigger(trigA);
		dlg.Append(&edBtn);

		GuiImage dlBg(4, 4, (GXColor){108, 38, 38, 255}); dlBg.SetScaleX((float)bw4 / 4.0f); dlBg.SetScaleY(34.0f / 4.0f);
		GuiImage dlBgO(4, 4, (GXColor){164, 56, 56, 255}); dlBgO.SetScaleX((float)bw4 / 4.0f); dlBgO.SetScaleY(34.0f / 4.0f);
		GuiText dlTxt("Del", 12, (GXColor){255, 255, 255, 255});
		GuiButton dlBtn(bw4, 34);
		dlBtn.SetAlignment(ALIGN_LEFT, ALIGN_TOP); dlBtn.SetPosition(paneX + 26 + bw4 * 3, screenheight - 44);
		dlBtn.SetImage(&dlBg); dlBtn.SetImageOver(&dlBgO); dlBtn.SetLabel(&dlTxt); dlBtn.SetTrigger(trigA);
		dlg.Append(&dlBtn);

		SuspendGui();
		mainWindow->SetVisible(true);
		mainWindow->Append(&dlg);
		ResumeGui();

		int act = 0; int targetCm = -1;
		while(act == 0 && !guiShutdown && controlledbygui == 0)
		{
			usleep(THREAD_SLEEP);
			if(xBtn.GetState() == STATE_CLICKED) act = 1;
			else if(upBtn.GetState() == STATE_CLICKED) act = 2;
			else if(dnBtn.GetState() == STATE_CLICKED) act = 3;
			else if(cbBtn.GetState() == STATE_CLICKED || stickyCBtn.GetState() == STATE_CLICKED) act = 4;
			else if(rpBtn.GetState() == STATE_CLICKED) act = 7;
			else if(edBtn.GetState() == STATE_CLICKED) act = 8;
			else if(dlBtn.GetState() == STATE_CLICKED) act = 9;
			else if(topBtn.GetState() == STATE_CLICKED) act = 6;
			else if(refBtn.GetState() == STATE_CLICKED) act = 5;
			else if(ticks_to_millisecs(gettime()) - lastPollMs > (liveChatMode ? 15000 : 60000))
			{
				lastPollMs = ticks_to_millisecs(gettime());
				act = 5;
			}
			else
			{
				for(int ci = 0; ci < drawn; ci++)
				{
					if(repBtns[ci] && repBtns[ci]->GetState() == STATE_CLICKED) { act = 20; targetCm = cmIdxMap[ci]; break; }
					if(moreBtns[ci] && moreBtns[ci]->GetState() == STATE_CLICKED) { act = 21; targetCm = cmIdxMap[ci]; break; }
					if(lkCmBtns[ci] && lkCmBtns[ci]->GetState() == STATE_CLICKED) { act = 22; targetCm = cmIdxMap[ci]; break; }
					if(htCmBtns[ci] && htCmBtns[ci]->GetState() == STATE_CLICKED) { act = 23; targetCm = cmIdxMap[ci]; break; }
				}
			}
		}

		SuspendGui();
		mainWindow->Remove(&dlg);
		ResumeGui();
		for(int i = 0; i < 6; i++)
		{
			if(pfpImgs[i]) delete pfpImgs[i];
			if(authorTxts[i]) delete authorTxts[i];
			if(bodyTxts[i]) delete bodyTxts[i];
			if(repBtns[i]) delete repBtns[i];
			if(repTxts[i]) delete repTxts[i];
			if(repBgOs[i]) delete repBgOs[i];
			if(repBgs[i]) delete repBgs[i];
			if(moreBtns[i]) delete moreBtns[i];
			if(moreTxts[i]) delete moreTxts[i];
			if(moreBgOs[i]) delete moreBgOs[i];
			if(moreBgs[i]) delete moreBgs[i];
			if(cmEmojiImgs[i]) delete cmEmojiImgs[i];
			if(lkCmBtns[i]) delete lkCmBtns[i];
			if(lkCmTxts[i]) delete lkCmTxts[i];
			if(lkCmBgOs[i]) delete lkCmBgOs[i];
			if(lkCmBgs[i]) delete lkCmBgs[i];
			if(htCmBtns[i]) delete htCmBtns[i];
			if(htCmIcons[i]) delete htCmIcons[i];
			if(htCmBgOs[i]) delete htCmBgOs[i];
			if(htCmBgs[i]) delete htCmBgs[i];
		}

		if(act == 1) done = true;
		else if(act == 2) { if(scrollIdx > 0) scrollIdx--; }
		else if(act == 3) { if(scrollIdx + 1 < cnt) scrollIdx++; }
		else if(act == 6) { scrollIdx = 0; liveChatMode = !liveChatMode; }
		else if(act == 4)
		{
			if(!YouTubeCommentAuthReady())
			{
				if(WindowPrompt("Sign In", "Enable commenting on this Wii now? (one-time pairing code)", "Yes", "No") == 1)
					ShowForceSslAuthDialog();
			}
			else
			{
				char ctext[240] = {0};
				if(ShowCommentComposerDialog(ctext, sizeof(ctext)) && ctext[0])
				{
					char perr[128] = {0};
					ShowAction("Posting comment...");
					bool ok = YouTubeOAuthPostComment(videoId, ctext, perr, sizeof(perr));
					CancelAction();
					if(ok)
					{
						cnt = YouTubeFetchComments(videoId, cm, MAX_CM, err, sizeof(err));
						scrollIdx = 0;
					}
					else if(strstr(perr, "403") || strstr(perr, "force-ssl"))
					{
						if(WindowPrompt("Need Comment Auth", "HTTP 403. Run 1-time force-ssl auth now?", "Yes", "No") == 1)
							ShowForceSslAuthDialog();
					}
					else ErrorPrompt(perr[0] ? perr : "Could not post comment.");
				}
			}
		}
		else if(act == 7)
		{
			if(cnt <= 0 || scrollIdx >= cnt || !cm[scrollIdx].commentId[0])
				ErrorPrompt("No comment ID available to reply to.");
			else if(!YouTubeCommentAuthReady())
			{
				if(WindowPrompt("Sign In", "Enable commenting on this Wii now? (one-time pairing code)", "Yes", "No") == 1)
					ShowForceSslAuthDialog();
			}
			else
			{
				char rtext[240] = {0};
				if(ShowCommentComposerDialog(rtext, sizeof(rtext)) && rtext[0])
				{
					char perr[128] = {0};
					ShowAction("Posting reply...");
					bool ok = YouTubeOAuthReplyComment(cm[scrollIdx].commentId, rtext, perr, sizeof(perr));
					CancelAction();
					if(ok) InfoPrompt("Reply Posted", "Your reply is live on YouTube.");
					else ErrorPrompt(perr[0] ? perr : "Could not post reply.");
				}
			}
		}
		else if(act == 8)
		{
			if(cnt <= 0 || scrollIdx >= cnt || !cm[scrollIdx].commentId[0])
				ErrorPrompt("No comment ID available to edit.");
			else if(!YouTubeCommentAuthReady())
			{
				if(WindowPrompt("Sign In", "Enable commenting on this Wii now? (one-time pairing code)", "Yes", "No") == 1)
					ShowForceSslAuthDialog();
			}
			else
			{
				char etext[240];
				snprintf(etext, sizeof(etext), "%s", cm[scrollIdx].text);
				if(ShowCommentComposerDialog(etext, sizeof(etext)) && etext[0])
				{
					char perr[128] = {0};
					ShowAction("Editing comment...");
					bool ok = YouTubeOAuthEditComment(cm[scrollIdx].commentId, etext, perr, sizeof(perr));
					CancelAction();
					if(ok)
					{
						InfoPrompt("Comment Edited", "Your comment was updated on YouTube!");
						cnt = YouTubeFetchComments(videoId, cm, MAX_CM, err, sizeof(err));
					}
					else ErrorPrompt(perr[0] ? perr : "Could not edit comment.");
				}
			}
		}
		else if(act == 9)
		{
			if(cnt <= 0 || scrollIdx >= cnt || !cm[scrollIdx].commentId[0])
				ErrorPrompt("No comment ID available to delete.");
			else if(!YouTubeCommentAuthReady())
			{
				if(WindowPrompt("Sign In", "Enable commenting on this Wii now? (one-time pairing code)", "Yes", "No") == 1)
					ShowForceSslAuthDialog();
			}
			else if(WindowPrompt("Delete Comment", "Delete the top comment shown? (Must be your own comment)", "Delete", "Cancel") == 1)
			{
				char perr[128] = {0};
				ShowAction("Deleting comment...");
				bool ok = YouTubeOAuthDeleteComment(cm[scrollIdx].commentId, perr, sizeof(perr));
				CancelAction();
				if(ok)
				{
					InfoPrompt("Deleted", "Comment deleted from YouTube.");
					cnt = YouTubeFetchComments(videoId, cm, MAX_CM, err, sizeof(err));
					scrollIdx = 0;
				}
				else ErrorPrompt(perr[0] ? perr : "Could not delete comment.");
			}
		}
		else if(act == 22 && targetCm >= 0 && targetCm < 60)
		{
			s_cmLiked[targetCm] = !s_cmLiked[targetCm];
		}
		else if(act == 23 && targetCm >= 0 && targetCm < 60)
		{
			s_cmHearted[targetCm] = !s_cmHearted[targetCm];
		}
		else if(act == 20 && targetCm >= 0 && targetCm < cnt)
		{
			ShowCommentRepliesDialog(&cm[targetCm]);
		}
		else if(act == 21 && targetCm >= 0 && targetCm < cnt)
		{
			int mc = WindowPrompt("Your Comment", cm[targetCm].text, "Edit", "Delete");
			if(mc == 1)
			{
				char etext[240]; snprintf(etext, sizeof(etext), "%s", cm[targetCm].text);
				if(ShowCommentComposerDialog(etext, sizeof(etext)) && etext[0])
				{
					char perr[128] = {0};
					ShowAction("Editing comment...");
					bool ok = YouTubeOAuthEditComment(cm[targetCm].commentId, etext, perr, sizeof(perr));
					CancelAction();
					if(ok) { InfoPrompt("Edited", "Comment updated!"); { int _nc = YouTubeFetchComments(videoId, cm, MAX_CM, err, sizeof(err)); if(_nc > 0) cnt = _nc; } }
					else ErrorPrompt(perr[0] ? perr : "Edit failed.");
				}
			}
			else if(mc == 2 && WindowPrompt("Delete", "Delete this comment?", "Delete", "Cancel") == 1)
			{
				char perr[128] = {0};
				ShowAction("Deleting comment...");
				bool ok = YouTubeOAuthDeleteComment(cm[targetCm].commentId, perr, sizeof(perr));
				CancelAction();
				if(ok) { InfoPrompt("Deleted", "Comment removed."); { int _nc = YouTubeFetchComments(videoId, cm, MAX_CM, err, sizeof(err)); if(_nc > 0) cnt = _nc; } scrollIdx = 0; }
				else ErrorPrompt(perr[0] ? perr : "Delete failed.");
			}
		}
		else if(act == 5)
		{
			int ncnt = YouTubeFetchComments(videoId, cm, MAX_CM, err, sizeof(err));
			if(ncnt > 0) cnt = ncnt;
		}
	}

	for(int i = 0; i < 15; i++)
		if(pfpData[i]) delete pfpData[i];
	free(cm);
}

static GXColor wt_accent_color();

static void ShowPostViewerDialog(const YTVideoCard *card)
{
	if(!card) return;
	int totalImgs = (card->postImageCount > 0) ? card->postImageCount : (card->thumbUrl[0] ? 1 : 0);
	if(totalImgs > 4) totalImgs = 4;

	GuiImageData *imgDatas[4] = {NULL};
	for(int i = 0; i < totalImgs; i++)
	{
		const char *u = (card->postImageCount > 0) ? card->postImages[i] : card->thumbUrl;
		if(!u || !u[0]) continue;
		u8 *buf = (u8 *)mem2_malloc(131072, MEM2_OTHER);
		if(buf)
		{
			u32 got = http_request((char *)u, NULL, (char *)buf, 131072, true);
			if(got > 256) imgDatas[i] = new GuiImageData(buf, (int)got, GX_TF_RGBA8);
			mem2_free(buf, MEM2_OTHER);
		}
	}

	int curImg = 0;
	bool done = false;
	while(!done && !guiShutdown)
	{
		GuiWindow dlg(screenwidth, screenheight);
		GuiImage dim(4, 4, (GXColor){0, 0, 0, 215});
		dim.SetScaleX((float)screenwidth / 4.0f); dim.SetScaleY((float)screenheight / 4.0f);
		dlg.Append(&dim);

		GuiImage panel(4, 4, (GXColor){24, 24, 28, 255});
		panel.SetScaleX(560.0f / 4.0f); panel.SetScaleY(424.0f / 4.0f);
		panel.SetAlignment(ALIGN_CENTRE, ALIGN_MIDDLE);
		dlg.Append(&panel);

		char metaLine[140];
		if(card->postLikes[0])
			snprintf(metaLine, sizeof(metaLine), "%s   |   %s likes", card->meta[0] ? card->meta : "POST", card->postLikes);
		else
			snprintf(metaLine, sizeof(metaLine), "%s", card->meta[0] ? card->meta : "Community Post");
		GuiText meta(metaLine, 13, (GXColor){175, 190, 220, 255});
		meta.SetAlignment(ALIGN_CENTRE, ALIGN_TOP);
		meta.SetPosition(0, 40);
		dlg.Append(&meta);

		GuiImage *pImg = NULL;
		GuiImage *pImg2 = NULL;
		int y = 64;
		bool dualMode = (totalImgs == 2 && imgDatas[0] && imgDatas[1] &&
		                 imgDatas[0]->GetWidth() > 0 && imgDatas[1]->GetWidth() > 0);
		if(dualMode)
		{
			for(int di = 0; di < 2; di++)
			{
				int iw = imgDatas[di]->GetWidth(), ih = imgDatas[di]->GetHeight();
				float scW = 228.0f / (float)iw, scH = 142.0f / (float)ih;
				float sc = (scW < scH) ? scW : scH;
				int dw = (int)(iw * sc), dh = (int)(ih * sc);
				GuiImage *im = new GuiImage(imgDatas[di]);
				im->SetAlignment(ALIGN_CENTRE, ALIGN_TOP);
				im->SetPosition(di == 0 ? -124 : 124, y + (142 - dh) / 2);
				im->SetScale(dw, dh);
				dlg.Append(im);
				if(di == 0) pImg = im; else pImg2 = im;
			}
			y += 150;
		}
		else if(totalImgs > 0 && imgDatas[curImg] && imgDatas[curImg]->GetWidth() > 0 && imgDatas[curImg]->GetHeight() > 0)
		{
			int iw = imgDatas[curImg]->GetWidth();
			int ih = imgDatas[curImg]->GetHeight();
			float scW = 280.0f / (float)iw;
			float scH = 150.0f / (float)ih;
			float sc = (scW < scH) ? scW : scH;
			int dw = (int)(iw * sc);
			int dh = (int)(ih * sc);
			pImg = new GuiImage(imgDatas[curImg]);
			pImg->SetAlignment(ALIGN_CENTRE, ALIGN_TOP);
			pImg->SetPosition(0, y + (150 - dh) / 2);
			pImg->SetScale(dw, dh);
			dlg.Append(pImg);
			y += 156;
		}

		char slideLbl[24];
		snprintf(slideLbl, sizeof(slideLbl), "%d / %d", curImg + 1, totalImgs);
		GuiText slideTxt(slideLbl, 12, (GXColor){190, 195, 210, 255});
		slideTxt.SetAlignment(ALIGN_CENTRE, ALIGN_TOP);
		slideTxt.SetPosition(0, 220);
		if(totalImgs > 1 && !dualMode) dlg.Append(&slideTxt);

		GuiText txt(card->title, 13, (GXColor){245, 245, 248, 255});
		txt.SetAlignment(ALIGN_CENTRE, ALIGN_TOP);
		txt.SetPosition(0, y + (totalImgs > 1 ? 16 : 6));
		txt.SetWrap(true, 496);
		dlg.Append(&txt);
		y += (totalImgs > 1 ? 60 : 50);

		GuiImage *pollBgs[4] = {NULL};
		GuiImage *pollBars[4] = {NULL};
		GuiText *pollTxts[4] = {NULL};
		GXColor barCol = wt_accent_color();
		for(int pi = 0; pi < card->pollCount && pi < 4; pi++)
		{
			pollBgs[pi] = new GuiImage(4, 4, (GXColor){38, 44, 58, 255});
			pollBgs[pi]->SetScaleX(470.0f / 4.0f); pollBgs[pi]->SetScaleY(20.0f / 4.0f);
			pollBgs[pi]->SetAlignment(ALIGN_CENTRE, ALIGN_TOP);
			pollBgs[pi]->SetPosition(0, y - 2);
			dlg.Append(pollBgs[pi]);

			if(card->pollPctInt[pi] > 0)
			{
				float bw = 470.0f * ((float)card->pollPctInt[pi] / 100.0f);
				if(bw < 6.0f) bw = 6.0f;
				pollBars[pi] = new GuiImage(4, 4, barCol);
				pollBars[pi]->SetScaleX(bw / 4.0f); pollBars[pi]->SetScaleY(20.0f / 4.0f);
				pollBars[pi]->SetAlignment(ALIGN_LEFT, ALIGN_TOP);
				pollBars[pi]->SetPosition((screenwidth - 470) / 2, y - 2);
				dlg.Append(pollBars[pi]);
			}

			char pline[96];
			if(card->pollPercents[pi][0])
				snprintf(pline, sizeof(pline), "%s  (%s)", card->pollChoices[pi], card->pollPercents[pi]);
			else
				snprintf(pline, sizeof(pline), "[Poll] %s", card->pollChoices[pi]);
			pollTxts[pi] = new GuiText(pline, 12, (GXColor){238, 244, 255, 255});
			pollTxts[pi]->SetAlignment(ALIGN_CENTRE, ALIGN_TOP);
			pollTxts[pi]->SetPosition(0, y);
			pollTxts[pi]->SetMaxWidth(452);
			dlg.Append(pollTxts[pi]);
			y += 24;
		}

		GuiImage lBg(4, 4, (GXColor){48, 52, 62, 255}); lBg.SetScaleX(38.0f / 4.0f); lBg.SetScaleY(30.0f / 4.0f);
		GuiImage lBgO(4, 4, (GXColor){90, 96, 112, 255}); lBgO.SetScaleX(38.0f / 4.0f); lBgO.SetScaleY(30.0f / 4.0f);
		GuiText lTxt("<", 16, (GXColor){255, 255, 255, 255});
		GuiButton lBtn(38, 30);
		lBtn.SetAlignment(ALIGN_CENTRE, ALIGN_TOP); lBtn.SetPosition(-175, 126);
		lBtn.SetImage(&lBg); lBtn.SetImageOver(&lBgO); lBtn.SetLabel(&lTxt); lBtn.SetTrigger(trigA); lBtn.SetTrigger(trigLeft);

		GuiImage rBg(4, 4, (GXColor){48, 52, 62, 255}); rBg.SetScaleX(38.0f / 4.0f); rBg.SetScaleY(30.0f / 4.0f);
		GuiImage rBgO(4, 4, (GXColor){90, 96, 112, 255}); rBgO.SetScaleX(38.0f / 4.0f); rBgO.SetScaleY(30.0f / 4.0f);
		GuiText rTxt(">", 16, (GXColor){255, 255, 255, 255});
		GuiButton rBtn(38, 30);
		rBtn.SetAlignment(ALIGN_CENTRE, ALIGN_TOP); rBtn.SetPosition(175, 126);
		rBtn.SetImage(&rBg); rBtn.SetImageOver(&rBgO); rBtn.SetLabel(&rTxt); rBtn.SetTrigger(trigA); rBtn.SetTrigger(trigRight);
		if(totalImgs > 1 && !dualMode) { dlg.Append(&lBtn); dlg.Append(&rBtn); }

		GuiImage cmBg(4, 4, (GXColor){48, 52, 62, 255}); cmBg.SetScaleX(148.0f / 4.0f); cmBg.SetScaleY(32.0f / 4.0f);
		GuiImage cmBgO(4, 4, (GXColor){90, 96, 112, 255}); cmBgO.SetScaleX(148.0f / 4.0f); cmBgO.SetScaleY(32.0f / 4.0f);
		GuiText cmTxt("Comment", 14, (GXColor){255, 255, 255, 255});
		GuiButton cmBtn(148, 32);
		cmBtn.SetAlignment(ALIGN_CENTRE, ALIGN_BOTTOM); cmBtn.SetPosition(-90, -40);
		cmBtn.SetImage(&cmBg); cmBtn.SetImageOver(&cmBgO); cmBtn.SetLabel(&cmTxt); cmBtn.SetTrigger(trigA);
		dlg.Append(&cmBtn);

		GuiImage clBg(4, 4, (GXColor){170, 36, 36, 255}); clBg.SetScaleX(148.0f / 4.0f); clBg.SetScaleY(32.0f / 4.0f);
		GuiImage clBgO(4, 4, (GXColor){215, 60, 60, 255}); clBgO.SetScaleX(148.0f / 4.0f); clBgO.SetScaleY(32.0f / 4.0f);
		GuiText clTxt("Close (B)", 14, (GXColor){255, 255, 255, 255});
		GuiButton clBtn(148, 32);
		clBtn.SetAlignment(ALIGN_CENTRE, ALIGN_BOTTOM); clBtn.SetPosition(90, -40);
		clBtn.SetImage(&clBg); clBtn.SetImageOver(&clBgO); clBtn.SetLabel(&clTxt); clBtn.SetTrigger(trigA); clBtn.SetTrigger(trigB);
		dlg.Append(&clBtn);

		SuspendGui();
		mainWindow->SetVisible(true);
		mainWindow->Append(&dlg);
		ResumeGui();

		int act = 0;
		while(act == 0 && !guiShutdown)
		{
			usleep(THREAD_SLEEP);
			if(clBtn.GetState() == STATE_CLICKED) act = 1;
			else if(totalImgs > 1 && lBtn.GetState() == STATE_CLICKED) act = 2;
			else if(totalImgs > 1 && rBtn.GetState() == STATE_CLICKED) act = 3;
			else if(cmBtn.GetState() == STATE_CLICKED) act = 4;
		}

		SuspendGui();
		mainWindow->Remove(&dlg);
		ResumeGui();
		if(pImg) delete pImg;
		if(pImg2) delete pImg2;
		for(int pi = 0; pi < 4; pi++)
		{
			if(pollTxts[pi]) delete pollTxts[pi];
			if(pollBars[pi]) delete pollBars[pi];
			if(pollBgs[pi]) delete pollBgs[pi];
		}

		if(act == 1) done = true;
		else if(act == 2) curImg = (curImg + totalImgs - 1) % totalImgs;
		else if(act == 3) curImg = (curImg + 1) % totalImgs;
		else if(act == 4) InfoPrompt("Post Comments", "Community post replies require YouTube web or wiitube.org/remote.");
	}

	for(int i = 0; i < 4; i++) if(imgDatas[i]) delete imgDatas[i];
}

static void ShowVideoLikeAction(const char *videoId)
{
	char err[128] = {0};
	ShowAction("Liking video...");
	bool ok = YouTubeOAuthLikeVideo(videoId, err, sizeof(err));
	CancelAction();
	if(ok) InfoPrompt("Liked!", "Video liked on YouTube.");
	else ErrorPrompt(err[0] ? err : "Could not like video.");
}

static void ShowVideoCommentAction(const char *videoId)
{
	if(!YouTubeCommentAuthReady())
	{
		if(WindowPrompt("Sign In", "Enable commenting on this Wii now? (one-time pairing code)", "Yes", "No") == 1)
			ShowForceSslAuthDialog();
		return;
	}
	char ctext[240] = {0};
	if(!ShowCommentComposerDialog(ctext, sizeof(ctext)) || !ctext[0]) return;
	char err[128] = {0};
	ShowAction("Posting comment...");
	bool ok = YouTubeOAuthPostComment(videoId, ctext, err, sizeof(err));
	CancelAction();
	if(ok) InfoPrompt("Comment Posted", "Your comment is live on YouTube.");
	else if(strstr(err, "403") || strstr(err, "force-ssl"))
	{
		if(WindowPrompt("Need Comment Auth", "HTTP 403. Run 1-time force-ssl auth now?", "Yes", "No") == 1)
			ShowForceSslAuthDialog();
	}
	else ErrorPrompt(err[0] ? err : "Could not post comment.");
}

/* Theme accent persisted in WiiSettings.ytThemeAccent (settings.xml) */

static GXColor wt_accent_color()
{
	static const GXColor palette[5] = {
		{44, 82, 130, 255},   /* Classic Blue */
		{185, 36, 36, 255},   /* YouTube Red */
		{38, 120, 74, 255},   /* Emerald */
		{108, 62, 155, 255},  /* Purple */
		{168, 126, 32, 255},  /* Gold */
	};
	return palette[(WiiSettings.ytThemeAccent >= 0 && WiiSettings.ytThemeAccent < 5) ? WiiSettings.ytThemeAccent : 0];
}

static const char *wt_accent_name()
{
	static const char *const names[5] = {
		"Classic Blue", "YouTube Red", "Emerald", "Purple", "Gold"
	};
	return names[(WiiSettings.ytThemeAccent >= 0 && WiiSettings.ytThemeAccent < 5) ? WiiSettings.ytThemeAccent : 0];
}

static void ShowHistoryManagerDialog();

/* v1.1.0-beta1 global playback/queue/mini-player state */
static int g_wtSpeedIdx = 1; /* 0=0.75x, 1=1.0x, 2=1.25x, 3=1.5x, 4=2.0x */
static const float kWtSpeeds[5] = {0.75f, 1.0f, 1.25f, 1.5f, 2.0f};
static const char *const kWtSpeedLabels[5] = {"0.75x", "1.0x", "1.25x", "1.5x", "2.0x"};
static char g_miniVidId[16] = {0};
static char g_miniTitle[128] = {0};
static bool g_miniActive = false;
bool g_ytReloadRecommended = true;
static char g_wtQueueIds[18][16];
static char g_wtQueueTitles[18][128];
static int g_wtQueueCount = 0;
static int g_wtQueueIdx = -1;
static char g_wtAutoNextVid[16] = {0};
static char g_wtAutoNextTitle[128] = {0};

static void ShowBackendHealthDialog()
{
	if(!InitializeNetwork(false)) { ErrorPrompt("Network not initialized."); return; }
	ShowAction("Checking servers...");
	YTBackendHealth h;
	YouTubeCheckBackendHealth(&h);
	CancelAction();
	char msg[260];
	snprintf(msg, sizeof(msg),
		"Railway Proxy: %s\nRiiTube VOD: %s\nLive Tunnel: %s\n(%s)",
		h.railwayOk ? "ONLINE" : "OFFLINE",
		h.riitubeOk ? "ONLINE" : "OFFLINE",
		h.liveOk ? "ONLINE" : "OFFLINE",
		YouTubeGetLiveBaseUrl());
	int hc = WindowPrompt("Server Health", msg, "Switch Live URL", "Close");
	if(hc == 1)
	{
		if(strstr(WiiSettings.ytLiveUrl, "live.wiitube.org"))
			strcpy(WiiSettings.ytLiveUrl, "https://commented-queries-payments-arrange.trycloudflare.com");
		else
			strcpy(WiiSettings.ytLiveUrl, "https://live.wiitube.org");
		InfoPrompt("Live URL Updated", WiiSettings.ytLiveUrl);
	}
}

static void ClearWiiTubeTempCaches()
{
	remove("sd:/wiitube/cache_subs.dat");
	remove("sd:/wiitube/cache_home.dat");
	remove("sd:/wiitube/resume.cfg");
	remove("sd1:/apps/wiitube/captions.srt");
	g_miniActive = false;
	g_miniVidId[0] = 0;
	g_miniTitle[0] = 0;
	InfoPrompt("Cache Cleared", "Offline cache, resume timestamps, and captions cleared.");
}

static void ShowPlaylistManagerDialog()
{
	if(!YouTubeOAuthIsSignedIn())
	{
		ErrorPrompt("Sign in to create or manage playlists.");
		return;
	}
	bool done = false;
	while(!done && !guiShutdown)
	{
		YTPlaylistItem pls[10];
		ShowAction("Loading playlists...");
		int pcnt = YouTubeOAuthListMyPlaylists(pls, 10);
		CancelAction();

		GuiWindow dlg(screenwidth, screenheight);
		GuiImage dim(4, 4, (GXColor){0, 0, 0, 200});
		dim.SetScaleX((float)screenwidth / 4.0f); dim.SetScaleY((float)screenheight / 4.0f);
		dlg.Append(&dim);

		GuiImage panel(4, 4, (GXColor){20, 22, 28, 255});
		panel.SetScaleX(520.0f / 4.0f); panel.SetScaleY(360.0f / 4.0f);
		panel.SetAlignment(ALIGN_CENTRE, ALIGN_MIDDLE);
		dlg.Append(&panel);

		GuiText hdr("Manage Playlists", 19, (GXColor){255, 255, 255, 255});
		hdr.SetAlignment(ALIGN_CENTRE, ALIGN_MIDDLE); hdr.SetPosition(0, -148);
		dlg.Append(&hdr);

		GuiImage newBg(4, 4, wt_accent_color()); newBg.SetScaleX(220.0f / 4.0f); newBg.SetScaleY(32.0f / 4.0f);
		GuiImage newBgO(4, 4, (GXColor){88, 118, 168, 255}); newBgO.SetScaleX(220.0f / 4.0f); newBgO.SetScaleY(32.0f / 4.0f);
		GuiText newTxt("+ New Playlist", 14, (GXColor){255, 255, 255, 255});
		GuiButton newBtn(220, 32);
		newBtn.SetAlignment(ALIGN_CENTRE, ALIGN_MIDDLE); newBtn.SetPosition(0, -108);
		newBtn.SetImage(&newBg); newBtn.SetImageOver(&newBgO); newBtn.SetLabel(&newTxt); newBtn.SetTrigger(trigA);
		dlg.Append(&newBtn);

		int showN = pcnt > 5 ? 5 : pcnt;
		GuiButton *pBtns[5] = {NULL}; GuiImage *pBgs[5] = {NULL}; GuiImage *pBgOs[5] = {NULL}; GuiText *pTxts[5] = {NULL};
		for(int i = 0; i < showN; i++)
		{
			pBgs[i] = new GuiImage(4, 4, (GXColor){44, 48, 58, 255}); pBgs[i]->SetScaleX(420.0f / 4.0f); pBgs[i]->SetScaleY(32.0f / 4.0f);
			pBgOs[i] = new GuiImage(4, 4, (GXColor){86, 94, 112, 255}); pBgOs[i]->SetScaleX(420.0f / 4.0f); pBgOs[i]->SetScaleY(32.0f / 4.0f);
			pTxts[i] = new GuiText(pls[i].title, 13, (GXColor){245, 245, 248, 255}); pTxts[i]->SetMaxWidth(400);
			pBtns[i] = new GuiButton(420, 32);
			pBtns[i]->SetAlignment(ALIGN_CENTRE, ALIGN_MIDDLE); pBtns[i]->SetPosition(0, -62 + i * 38);
			pBtns[i]->SetImage(pBgs[i]); pBtns[i]->SetImageOver(pBgOs[i]); pBtns[i]->SetLabel(pTxts[i]); pBtns[i]->SetTrigger(trigA);
			dlg.Append(pBtns[i]);
		}

		GuiText cTxt("Close (B)", 14, (GXColor){210, 214, 224, 255});
		GuiButton cBtn(180, 30);
		cBtn.SetAlignment(ALIGN_CENTRE, ALIGN_MIDDLE); cBtn.SetPosition(0, 148);
		cBtn.SetLabel(&cTxt); cBtn.SetTrigger(trigA); cBtn.SetTrigger(trigB);
		dlg.Append(&cBtn);

		SuspendGui(); mainWindow->Append(&dlg); ResumeGui();
		int act = -1;
		while(act == -1 && !guiShutdown)
		{
			usleep(THREAD_SLEEP);
			if(cBtn.GetState() == STATE_CLICKED) act = -2;
			else if(newBtn.GetState() == STATE_CLICKED) act = 100;
			else for(int i = 0; i < showN; i++) if(pBtns[i]->GetState() == STATE_CLICKED) { act = i; break; }
		}
		SuspendGui(); mainWindow->Remove(&dlg); ResumeGui();
		for(int i = 0; i < showN; i++) { delete pBtns[i]; delete pTxts[i]; delete pBgOs[i]; delete pBgs[i]; }

		if(act == -2) done = true;
		else if(act == 100)
		{
			char title[80] = {0};
			OnScreenKeyboard(title, sizeof(title));
			if(title[0])
			{
				char newId[64] = {0}, err[128] = {0};
				ShowAction("Creating playlist...");
				bool ok = YouTubeOAuthCreatePlaylist(title, newId, sizeof(newId), err, sizeof(err));
				CancelAction();
				if(ok) InfoPrompt("Playlist Created", title);
				else ErrorPrompt(err[0] ? err : "Could not create playlist.");
			}
		}
		else if(act >= 0 && act < showN)
		{
			int choice = WindowPrompt(pls[act].title, "Choose action for this playlist:", "Rename", "Delete");
			char err[128] = {0};
			if(choice == 1)
			{
				char ntitle[80] = {0};
				strncpy(ntitle, pls[act].title, sizeof(ntitle) - 1);
				OnScreenKeyboard(ntitle, sizeof(ntitle));
				if(ntitle[0])
				{
					ShowAction("Renaming playlist...");
					bool ok = YouTubeOAuthRenamePlaylist(pls[act].id, ntitle, err, sizeof(err));
					CancelAction();
					if(ok) InfoPrompt("Renamed", "Playlist title updated!");
					else ErrorPrompt(err[0] ? err : "Rename failed.");
				}
			}
			else if(choice == 2)
			{
				if(WindowPrompt("Delete Playlist", "Permanently delete this playlist?", "Delete", "Cancel") == 1)
				{
					ShowAction("Deleting playlist...");
					bool ok = YouTubeOAuthDeletePlaylist(pls[act].id, err, sizeof(err));
					CancelAction();
					if(ok) InfoPrompt("Deleted", "Playlist removed.");
					else ErrorPrompt(err[0] ? err : "Delete failed.");
				}
			}
		}
	}
}

static void ShowChaptersDialog(const char *videoId)
{
	if(!videoId || strlen(videoId) != 11) return;
	ShowAction("Loading chapters...");
	YTVideoDetails det;
	bool ok = YouTubeFetchVideoDetails(videoId, &det);
	CancelAction();
	if(!ok || !det.description[0]) { ErrorPrompt("No description/chapters found."); return; }

	YTChapter chs[12];
	int cnt = YouTubeParseChapters(det.description, chs, 12);
	if(cnt <= 0) { ErrorPrompt("No timestamp chapters in description."); return; }

	GuiWindow dlg(screenwidth, screenheight);
	GuiImage dim(4, 4, (GXColor){0, 0, 0, 200});
	dim.SetScaleX((float)screenwidth / 4.0f); dim.SetScaleY((float)screenheight / 4.0f);
	dlg.Append(&dim);

	GuiImage panel(4, 4, (GXColor){20, 22, 28, 255});
	panel.SetScaleX(480.0f / 4.0f); panel.SetScaleY(360.0f / 4.0f);
	panel.SetAlignment(ALIGN_CENTRE, ALIGN_MIDDLE);
	dlg.Append(&panel);

	GuiText hdr("Chapters", 19, (GXColor){255, 255, 255, 255});
	hdr.SetAlignment(ALIGN_CENTRE, ALIGN_MIDDLE); hdr.SetPosition(0, -148);
	dlg.Append(&hdr);

	int showN = cnt > 7 ? 7 : cnt;
	GuiButton *btns[7] = {NULL}; GuiImage *bgs[7] = {NULL}; GuiImage *bgOs[7] = {NULL}; GuiText *txts[7] = {NULL};
	char lbls[7][96];
	for(int i = 0; i < showN; i++)
	{
		snprintf(lbls[i], sizeof(lbls[i]), "%d:%02d  %s", chs[i].seconds / 60, chs[i].seconds % 60, chs[i].title);
		bgs[i] = new GuiImage(4, 4, (GXColor){44, 48, 58, 255}); bgs[i]->SetScaleX(420.0f / 4.0f); bgs[i]->SetScaleY(30.0f / 4.0f);
		bgOs[i] = new GuiImage(4, 4, (GXColor){86, 94, 112, 255}); bgOs[i]->SetScaleX(420.0f / 4.0f); bgOs[i]->SetScaleY(30.0f / 4.0f);
		txts[i] = new GuiText(lbls[i], 13, (GXColor){245, 245, 248, 255}); txts[i]->SetMaxWidth(400);
		btns[i] = new GuiButton(420, 30);
		btns[i]->SetAlignment(ALIGN_CENTRE, ALIGN_MIDDLE); btns[i]->SetPosition(0, -102 + i * 34);
		btns[i]->SetImage(bgs[i]); btns[i]->SetImageOver(bgOs[i]); btns[i]->SetLabel(txts[i]); btns[i]->SetTrigger(trigA);
		dlg.Append(btns[i]);
	}

	GuiText cTxt("Close (B)", 14, (GXColor){210, 214, 224, 255});
	GuiButton cBtn(180, 30);
	cBtn.SetAlignment(ALIGN_CENTRE, ALIGN_MIDDLE); cBtn.SetPosition(0, 148);
	cBtn.SetLabel(&cTxt); cBtn.SetTrigger(trigA); cBtn.SetTrigger(trigB);
	dlg.Append(&cBtn);

	SuspendGui(); mainWindow->Append(&dlg); ResumeGui();
	int act = -1;
	while(act == -1 && !guiShutdown)
	{
		usleep(THREAD_SLEEP);
		if(cBtn.GetState() == STATE_CLICKED) act = -2;
		else for(int i = 0; i < showN; i++) if(btns[i]->GetState() == STATE_CLICKED) { act = i; break; }
	}
	SuspendGui(); mainWindow->Remove(&dlg); ResumeGui();
	for(int i = 0; i < showN; i++) { delete btns[i]; delete txts[i]; delete bgOs[i]; delete bgs[i]; }

	if(act >= 0 && act < showN) wiiSeekPos(chs[act].seconds);
}

static bool ShowYouTubeCardGrid(const char *heading, const YTChannelInfo *chHeader,
                                YTVideoCard *cards, int count,
                                char *outVid, size_t outVidCap,
                                char *outTitle, size_t outTitleCap,
                                int activeTab, int *outTab);


static bool ShowYouTubeChannelPage(const char *channelId, const YTChannelInfo *initInfo,
	char *outVid, size_t outVidCap, char *outTitle, size_t outTitleCap);
static bool PlayYouTubeVideoById(const char *vid, const char *title)
{
	if(!vid || strlen(vid) != 11) return false;
	char pwatch[64];
	snprintf(pwatch, sizeof(pwatch), "yt://watch/%s", vid);
	ShowAction("Loading video...");
	http_set_status_cb(ShowAction);
	YTStreamInfo yt;
	bool ok = YouTubeResolveStream(pwatch, &yt);
	http_set_status_cb(NULL);
	CancelAction();
	if(!ok) { ErrorPrompt(yt.error[0] ? yt.error : "Could not resolve stream."); return false; }
	snprintf(loadedFileDisplay, 128, "%s", yt.title[0] ? yt.title : (title ? title : "YouTube Video"));
	wiiSetUserAgent(yt.userAgent);
	wiiSetAudioStream(yt.audioUrl[0] ? yt.audioUrl : NULL);
	strncpy(loadedFile, yt.videoUrl, 2047);
	loadedFile[2047] = 0;
	strcpy(loadedDevice, "internet");
	return (LoadNewFile() == 1);
}

static void UpdateBellBadge()
{
	if(!topBellBadgeBg || !topBellBadgeTxt) return;
	int uc = YouTubeGetUnreadNotificationCount();
	if(YouTubeOAuthIsSignedIn() && uc > 0)
	{
		char nb[8];
		if(uc > 9) strcpy(nb, "9+");
		else snprintf(nb, sizeof(nb), "%d", uc);
		topBellBadgeTxt->SetText(nb);
		topBellBadgeBg->SetVisible(true);
		topBellBadgeTxt->SetVisible(true);
	}
	else
	{
		topBellBadgeBg->SetVisible(false);
		topBellBadgeTxt->SetVisible(false);
	}
}

static void ShowCreateDropdownDialog()
{
	GuiWindow dlg(screenwidth, screenheight);
	GuiImage dim(4, 4, (GXColor){0, 0, 0, 120});
	dim.SetScaleX((float)screenwidth / 4.0f); dim.SetScaleY((float)screenheight / 4.0f);
	dlg.Append(&dim);
	GuiImage panel(4, 4, (GXColor){28, 30, 36, 255});
	panel.SetScaleX(176.0f / 4.0f); panel.SetScaleY(108.0f / 4.0f);
	panel.SetAlignment(ALIGN_RIGHT, ALIGN_TOP); panel.SetPosition(-136, 62);
	dlg.Append(&panel);
	GuiImage bdr(4, 4, (GXColor){70, 74, 86, 255});
	bdr.SetScaleX(178.0f / 4.0f); bdr.SetScaleY(110.0f / 4.0f);
	bdr.SetAlignment(ALIGN_RIGHT, ALIGN_TOP); bdr.SetPosition(-135, 61);
	dlg.Append(&bdr);
	dlg.Append(&panel);

	GuiImage postBg(4, 4, (GXColor){38, 40, 48, 255}); postBg.SetScaleX(160.0f / 4.0f); postBg.SetScaleY(38.0f / 4.0f);
	GuiImage postBgO(4, 4, (GXColor){70, 76, 92, 255}); postBgO.SetScaleX(160.0f / 4.0f); postBgO.SetScaleY(38.0f / 4.0f);
	GuiImage *pIcon = railPostsData ? new GuiImage(railPostsData) : NULL;
	if(pIcon) { pIcon->SetScale(20, 20); pIcon->SetPosition(10, 9); }
	GuiText postLbl("Post", 16, (GXColor){255, 255, 255, 255}); postLbl.SetAlignment(ALIGN_LEFT, ALIGN_MIDDLE); postLbl.SetPosition(40, 0);
	GuiButton postBtn(160, 38); postBtn.SetAlignment(ALIGN_RIGHT, ALIGN_TOP); postBtn.SetPosition(-144, 70);
	postBtn.SetImage(&postBg); postBtn.SetImageOver(&postBgO); postBtn.SetLabel(&postLbl);
	if(pIcon) postBtn.SetIcon(pIcon);
	postBtn.SetTrigger(trigA);
	dlg.Append(&postBtn);

	GuiImage vidBg(4, 4, (GXColor){38, 40, 48, 255}); vidBg.SetScaleX(160.0f / 4.0f); vidBg.SetScaleY(38.0f / 4.0f);
	GuiImage vidBgO(4, 4, (GXColor){70, 76, 92, 255}); vidBgO.SetScaleX(160.0f / 4.0f); vidBgO.SetScaleY(38.0f / 4.0f);
	GuiImage *vIcon = topVideoData ? new GuiImage(topVideoData) : NULL;
	if(vIcon) { vIcon->SetScale(20, 20); vIcon->SetPosition(10, 9); }
	GuiText vidLbl("Video", 16, (GXColor){255, 255, 255, 255}); vidLbl.SetAlignment(ALIGN_LEFT, ALIGN_MIDDLE); vidLbl.SetPosition(40, 0);
	GuiButton vidBtn(160, 38); vidBtn.SetAlignment(ALIGN_RIGHT, ALIGN_TOP); vidBtn.SetPosition(-144, 114);
	vidBtn.SetImage(&vidBg); vidBtn.SetImageOver(&vidBgO); vidBtn.SetLabel(&vidLbl);
	if(vIcon) vidBtn.SetIcon(vIcon);
	vidBtn.SetTrigger(trigA);
	dlg.Append(&vidBtn);

	SuspendGui(); mainWindow->Append(&dlg); ResumeGui();
	int act = 0;
	while(act == 0 && !ExitRequested)
	{
		usleep(THREAD_SLEEP);
		if(postBtn.GetState() == STATE_CLICKED) act = 1;
		else if(vidBtn.GetState() == STATE_CLICKED) act = 2;
		for(int wp = 0; wp < 4; wp++) {
			u32 wd = userInput[wp].wpad ? userInput[wp].wpad->btns_d : 0;
			u16 pd = userInput[wp].pad.btns_d;
			if((wd & (WPAD_BUTTON_B | WPAD_BUTTON_HOME)) || (pd & PAD_BUTTON_B)) act = -1;
		}
	}
	SuspendGui(); mainWindow->Remove(&dlg); ResumeGui();
	if(pIcon) delete pIcon;
	if(vIcon) delete vIcon;

	if(act == 1)
	{
		InfoPrompt("Create Post", "Community Posts can be browsed in the Posts tab on the left rail. Posting from Wii requires YouTube Studio.");
	}
	else if(act == 2)
	{
		ytUploadRequested = true;
	}
}

static bool ShowSubscribedChannelsDialog(char *outChId, size_t outChCap, char *outTitle, size_t outTitleCap)
{
	if(outChId && outChCap) outChId[0] = 0;
	if(outTitle && outTitleCap) outTitle[0] = 0;
	if(!YouTubeOAuthIsSignedIn()) { ErrorPrompt("Sign in to view Subscriptions."); return false; }
	if(!InitializeNetwork(false)) { ErrorPrompt("Unable to initialize network!"); return false; }

	ShowAction("Loading Subscriptions...");
	YTSubscriptionChannel *chans = (YTSubscriptionChannel *)mem2_malloc(sizeof(YTSubscriptionChannel) * 12, MEM2_OTHER);
	if(!chans) { CancelAction(); ErrorPrompt("Out of memory."); return false; }
	memset(chans, 0, sizeof(YTSubscriptionChannel) * 12);
	int cnt = YouTubeOAuthGetSubscribedChannels(chans, 12);
	CancelAction();
	UpdateBellBadge();

	if(cnt <= 0)
	{
		mem2_free(chans, MEM2_OTHER);
		ErrorPrompt("No subscribed channels found.");
		return false;
	}

	/* Preload channel avatars (first 8) safely */
	GuiImageData *avData[12] = {NULL};
	GuiImage *avImg[12] = {NULL};
	char *avbuf = (char *)mem2_malloc(65536, MEM2_OTHER);
	if(avbuf)
	{
		for(int i = 0; i < cnt && i < 8; i++)
		{
			if(!chans[i].avatarUrl[0]) continue;
			u32 an = http_get_fast(chans[i].avatarUrl, avbuf, 65536);
			if(an > 64)
			{
				GuiImageData *d = new GuiImageData((u8 *)avbuf, (int)an, GX_TF_RGBA8);
				if(d && d->GetImage())
				{
					avData[i] = d;
					avImg[i] = new GuiImage(d);
					avImg[i]->SetScale(32, 32);
				}
				else if(d) delete d;
			}
		}
		mem2_free(avbuf, MEM2_OTHER);
	}

	GuiWindow dlg(screenwidth, screenheight);
	GuiImage dim(4, 4, (GXColor){0, 0, 0, 210});
	dim.SetScaleX((float)screenwidth / 4.0f); dim.SetScaleY((float)screenheight / 4.0f);
	dlg.Append(&dim);
	GuiImage panel(4, 4, (GXColor){22, 24, 28, 255});
	panel.SetScaleX(520.0f / 4.0f); panel.SetScaleY(390.0f / 4.0f);
	panel.SetAlignment(ALIGN_CENTRE, ALIGN_MIDDLE);
	dlg.Append(&panel);
	GuiText hdr("Subscriptions", 22, (GXColor){255, 255, 255, 255});
	hdr.SetAlignment(ALIGN_CENTRE, ALIGN_MIDDLE); hdr.SetPosition(0, -166);
	dlg.Append(&hdr);

	GuiButton *rowBtn[12] = {NULL};
	GuiImage *rowBg[12] = {NULL};
	GuiImage *rowBgO[12] = {NULL};
	GuiImage *rowDot[12] = {NULL};
	GuiText *rowTxt[12] = {NULL};
	GuiText *rowSub[12] = {NULL};
	int perPage = 6;
	int page = 0;
	int maxPage = (cnt - 1) / perPage;

	for(int i = 0; i < cnt && i < 12; i++)
	{
		int slot = i % perPage;
		rowBg[i] = new GuiImage(4, 4, (GXColor){34, 36, 44, 255});
		rowBg[i]->SetScaleX(480.0f / 4.0f); rowBg[i]->SetScaleY(46.0f / 4.0f);
		rowBgO[i] = new GuiImage(4, 4, (GXColor){64, 70, 86, 255});
		rowBgO[i]->SetScaleX(480.0f / 4.0f); rowBgO[i]->SetScaleY(46.0f / 4.0f);
		rowTxt[i] = new GuiText(chans[i].title[0] ? chans[i].title : chans[i].channelId, 16, (GXColor){255, 255, 255, 255});
		rowTxt[i]->SetAlignment(ALIGN_LEFT, ALIGN_TOP); rowTxt[i]->SetPosition(54, 6); rowTxt[i]->SetMaxWidth(380);
		rowSub[i] = new GuiText(chans[i].latestTitle[0] ? chans[i].latestTitle : "Open channel", 12, (GXColor){170, 175, 190, 255});
		rowSub[i]->SetAlignment(ALIGN_LEFT, ALIGN_TOP); rowSub[i]->SetPosition(54, 26); rowSub[i]->SetMaxWidth(380);
		rowBtn[i] = new GuiButton(480, 46);
		rowBtn[i]->SetAlignment(ALIGN_CENTRE, ALIGN_MIDDLE);
		rowBtn[i]->SetPosition(0, -110 + slot * 52);
		rowBtn[i]->SetImage(rowBg[i]); rowBtn[i]->SetImageOver(rowBgO[i]);
		rowBtn[i]->SetLabel(rowTxt[i], 0); rowBtn[i]->SetLabel(rowSub[i], 1);
		if(avImg[i]) { avImg[i]->SetPosition(12, 7); rowBtn[i]->SetIcon(avImg[i]); }
		rowBtn[i]->SetTrigger(trigA);
		dlg.Append(rowBtn[i]);
		if(chans[i].hasNew)
		{
			rowDot[i] = new GuiImage(4, 4, (GXColor){255, 56, 56, 255});
			rowDot[i]->SetScaleX(10.0f / 4.0f); rowDot[i]->SetScaleY(10.0f / 4.0f);
			rowDot[i]->SetAlignment(ALIGN_CENTRE, ALIGN_MIDDLE);
			rowDot[i]->SetPosition(222, -110 + slot * 52);
			dlg.Append(rowDot[i]);
		}
		bool vis = (i < perPage);
		rowBtn[i]->SetVisible(vis);
		if(rowDot[i]) rowDot[i]->SetVisible(vis);
	}

	GuiImage closeBg(4, 4, (GXColor){60, 64, 76, 255}); closeBg.SetScaleX(110.0f / 4.0f); closeBg.SetScaleY(32.0f / 4.0f);
	GuiImage closeBgO(4, 4, (GXColor){90, 96, 114, 255}); closeBgO.SetScaleX(110.0f / 4.0f); closeBgO.SetScaleY(32.0f / 4.0f);
	GuiText closeTxt("Close (B)", 15, (GXColor){255, 255, 255, 255});
	GuiButton closeBtn(110, 32); closeBtn.SetAlignment(ALIGN_CENTRE, ALIGN_MIDDLE); closeBtn.SetPosition(0, 170);
	closeBtn.SetImage(&closeBg); closeBtn.SetImageOver(&closeBgO); closeBtn.SetLabel(&closeTxt); closeBtn.SetTrigger(trigA);
	dlg.Append(&closeBtn);

	GuiImage nextBg(4, 4, (GXColor){48, 52, 64, 255}); nextBg.SetScaleX(88.0f / 4.0f); nextBg.SetScaleY(32.0f / 4.0f);
	GuiImage nextBgO(4, 4, (GXColor){80, 86, 102, 255}); nextBgO.SetScaleX(88.0f / 4.0f); nextBgO.SetScaleY(32.0f / 4.0f);
	GuiText nextTxt("Next >", 14, (GXColor){255, 255, 255, 255});
	GuiButton nextBtn(88, 32); nextBtn.SetAlignment(ALIGN_CENTRE, ALIGN_MIDDLE); nextBtn.SetPosition(170, 170);
	nextBtn.SetImage(&nextBg); nextBtn.SetImageOver(&nextBgO); nextBtn.SetLabel(&nextTxt); nextBtn.SetTrigger(trigA);
	if(maxPage > 0) dlg.Append(&nextBtn);

	SuspendGui(); mainWindow->Append(&dlg); ResumeGui();
	int picked = -1;
	bool done = false;
	while(!done && !ExitRequested)
	{
		usleep(THREAD_SLEEP);
		if(closeBtn.GetState() == STATE_CLICKED) { done = true; break; }
		if(maxPage > 0 && nextBtn.GetState() == STATE_CLICKED)
		{
			nextBtn.ResetState();
			page = (page + 1) % (maxPage + 1);
			SuspendGui();
			for(int i = 0; i < cnt && i < 12; i++)
			{
				bool vis = (i >= page * perPage && i < (page + 1) * perPage);
				if(rowBtn[i]) rowBtn[i]->SetVisible(vis);
				if(rowDot[i]) rowDot[i]->SetVisible(vis);
			}
			ResumeGui();
		}
		for(int i = 0; i < cnt && i < 12; i++)
		{
			if(rowBtn[i] && rowBtn[i]->IsVisible() && rowBtn[i]->GetState() == STATE_CLICKED)
			{
				picked = i; done = true; break;
			}
		}
		for(int wp = 0; wp < 4; wp++) {
			u32 wd = userInput[wp].wpad ? userInput[wp].wpad->btns_d : 0;
			u16 pd = userInput[wp].pad.btns_d;
			if((wd & (WPAD_BUTTON_B | WPAD_BUTTON_HOME)) || (pd & PAD_BUTTON_B)) { done = true; break; }
		}
	}
	SuspendGui(); mainWindow->Remove(&dlg); ResumeGui();

	bool ok = false;
	if(picked >= 0 && picked < cnt)
	{
		if(chans[picked].latestVideoId[0])
			YouTubeMarkChannelSeen(chans[picked].channelId, chans[picked].latestVideoId);
		UpdateBellBadge();
		if(outChId && outChCap) { strncpy(outChId, chans[picked].channelId, outChCap - 1); outChId[outChCap - 1] = 0; }
		if(outTitle && outTitleCap) { strncpy(outTitle, chans[picked].title, outTitleCap - 1); outTitle[outTitleCap - 1] = 0; }
		ok = true;
	}

	for(int i = 0; i < 12; i++)
	{
		if(rowBtn[i]) delete rowBtn[i];
		if(rowBg[i]) delete rowBg[i];
		if(rowBgO[i]) delete rowBgO[i];
		if(rowDot[i]) delete rowDot[i];
		if(rowTxt[i]) delete rowTxt[i];
		if(rowSub[i]) delete rowSub[i];
		if(avImg[i]) delete avImg[i];
		if(avData[i]) delete avData[i];
	}
	mem2_free(chans, MEM2_OTHER);
	return ok;
}

static bool ShowNotificationsDialog(char *outVid, size_t outVidCap, char *outTitle, size_t outTitleCap)
{
	if(outVid && outVidCap) outVid[0] = 0;
	if(outTitle && outTitleCap) outTitle[0] = 0;
	if(!YouTubeOAuthIsSignedIn()) { ErrorPrompt("Sign in to view Notifications."); return false; }
	if(!InitializeNetwork(false)) { ErrorPrompt("Unable to initialize network!"); return false; }

	ShowAction("Loading Notifications...");
	YTSubscriptionChannel *chans = (YTSubscriptionChannel *)mem2_malloc(sizeof(YTSubscriptionChannel) * 10, MEM2_OTHER);
	if(!chans) { CancelAction(); ErrorPrompt("Out of memory."); return false; }
	memset(chans, 0, sizeof(YTSubscriptionChannel) * 10);
	int cnt = YouTubeOAuthGetSubscribedChannels(chans, 10);
	CancelAction();
	UpdateBellBadge();

	/* Keep only channels that have a latestVideoId */
	int n = 0;
	int idxMap[10] = {0};
	for(int i = 0; i < cnt && n < 8; i++)
	{
		if(chans[i].latestVideoId[0]) idxMap[n++] = i;
	}
	if(n <= 0)
	{
		mem2_free(chans, MEM2_OTHER);
		InfoPrompt("Notifications", "No new uploads from your subscriptions.");
		return false;
	}

	GuiWindow dlg(screenwidth, screenheight);
	GuiImage dim(4, 4, (GXColor){0, 0, 0, 210});
	dim.SetScaleX((float)screenwidth / 4.0f); dim.SetScaleY((float)screenheight / 4.0f);
	dlg.Append(&dim);
	GuiImage panel(4, 4, (GXColor){22, 24, 28, 255});
	panel.SetScaleX(520.0f / 4.0f); panel.SetScaleY(390.0f / 4.0f);
	panel.SetAlignment(ALIGN_CENTRE, ALIGN_MIDDLE);
	dlg.Append(&panel);
	GuiText hdr("Notifications", 22, (GXColor){255, 255, 255, 255});
	hdr.SetAlignment(ALIGN_CENTRE, ALIGN_MIDDLE); hdr.SetPosition(0, -166);
	dlg.Append(&hdr);

	GuiButton *rowBtn[8] = {NULL};
	GuiImage *rowBg[8] = {NULL};
	GuiImage *rowBgO[8] = {NULL};
	GuiText *rowTxt[8] = {NULL};
	GuiText *rowSub[8] = {NULL};
	for(int i = 0; i < n && i < 6; i++)
	{
		int ci = idxMap[i];
		rowBg[i] = new GuiImage(4, 4, (GXColor){34, 36, 44, 255});
		rowBg[i]->SetScaleX(480.0f / 4.0f); rowBg[i]->SetScaleY(46.0f / 4.0f);
		rowBgO[i] = new GuiImage(4, 4, (GXColor){64, 70, 86, 255});
		rowBgO[i]->SetScaleX(480.0f / 4.0f); rowBgO[i]->SetScaleY(46.0f / 4.0f);
		char line[128];
		snprintf(line, sizeof(line), "%s%s", chans[ci].hasNew ? "* " : "", chans[ci].title);
		rowTxt[i] = new GuiText(line, 15, (GXColor){255, 255, 255, 255});
		rowTxt[i]->SetAlignment(ALIGN_LEFT, ALIGN_TOP); rowTxt[i]->SetPosition(14, 6); rowTxt[i]->SetMaxWidth(450);
		rowSub[i] = new GuiText(chans[ci].latestTitle, 12, (GXColor){185, 190, 205, 255});
		rowSub[i]->SetAlignment(ALIGN_LEFT, ALIGN_TOP); rowSub[i]->SetPosition(14, 26); rowSub[i]->SetMaxWidth(450);
		rowBtn[i] = new GuiButton(480, 46);
		rowBtn[i]->SetAlignment(ALIGN_CENTRE, ALIGN_MIDDLE);
		rowBtn[i]->SetPosition(0, -110 + i * 52);
		rowBtn[i]->SetImage(rowBg[i]); rowBtn[i]->SetImageOver(rowBgO[i]);
		rowBtn[i]->SetLabel(rowTxt[i], 0); rowBtn[i]->SetLabel(rowSub[i], 1);
		rowBtn[i]->SetTrigger(trigA);
		dlg.Append(rowBtn[i]);
	}

	GuiImage closeBg(4, 4, (GXColor){60, 64, 76, 255}); closeBg.SetScaleX(110.0f / 4.0f); closeBg.SetScaleY(32.0f / 4.0f);
	GuiImage closeBgO(4, 4, (GXColor){90, 96, 114, 255}); closeBgO.SetScaleX(110.0f / 4.0f); closeBgO.SetScaleY(32.0f / 4.0f);
	GuiText closeTxt("Close (B)", 15, (GXColor){255, 255, 255, 255});
	GuiButton closeBtn(110, 32); closeBtn.SetAlignment(ALIGN_CENTRE, ALIGN_MIDDLE); closeBtn.SetPosition(0, 170);
	closeBtn.SetImage(&closeBg); closeBtn.SetImageOver(&closeBgO); closeBtn.SetLabel(&closeTxt); closeBtn.SetTrigger(trigA);
	dlg.Append(&closeBtn);

	SuspendGui(); mainWindow->Append(&dlg); ResumeGui();
	int picked = -1;
	bool done = false;
	while(!done && !ExitRequested)
	{
		usleep(THREAD_SLEEP);
		if(closeBtn.GetState() == STATE_CLICKED) { done = true; break; }
		for(int i = 0; i < n && i < 6; i++)
		{
			if(rowBtn[i] && rowBtn[i]->GetState() == STATE_CLICKED) { picked = i; done = true; break; }
		}
		for(int wp = 0; wp < 4; wp++) {
			u32 wd = userInput[wp].wpad ? userInput[wp].wpad->btns_d : 0;
			u16 pd = userInput[wp].pad.btns_d;
			if((wd & (WPAD_BUTTON_B | WPAD_BUTTON_HOME)) || (pd & PAD_BUTTON_B)) { done = true; break; }
		}
	}
	SuspendGui(); mainWindow->Remove(&dlg); ResumeGui();

	bool ok = false;
	if(picked >= 0 && picked < n)
	{
		int ci = idxMap[picked];
		YouTubeMarkChannelSeen(chans[ci].channelId, chans[ci].latestVideoId);
		UpdateBellBadge();
		if(outVid && outVidCap) { strncpy(outVid, chans[ci].latestVideoId, outVidCap - 1); outVid[outVidCap - 1] = 0; }
		if(outTitle && outTitleCap) { strncpy(outTitle, chans[ci].latestTitle, outTitleCap - 1); outTitle[outTitleCap - 1] = 0; }
		ok = true;
	}

	for(int i = 0; i < 8; i++)
	{
		if(rowBtn[i]) delete rowBtn[i];
		if(rowBg[i]) delete rowBg[i];
		if(rowBgO[i]) delete rowBgO[i];
		if(rowTxt[i]) delete rowTxt[i];
		if(rowSub[i]) delete rowSub[i];
	}
	mem2_free(chans, MEM2_OTHER);
	return ok;
}

static void ShowWiiTubeHubDialog()
{
	bool done = false;
	while(!done && !guiShutdown)
	{
		GXColor acc = wt_accent_color();
		GXColor accOver = {
			(u8)(acc.r + 36 > 255 ? 255 : acc.r + 36),
			(u8)(acc.g + 36 > 255 ? 255 : acc.g + 36),
			(u8)(acc.b + 36 > 255 ? 255 : acc.b + 36),
			255
		};

		GuiWindow dlg(screenwidth, screenheight);
		GuiImage dim(4, 4, (GXColor){0, 0, 0, 205});
		dim.SetScaleX((float)screenwidth / 4.0f); dim.SetScaleY((float)screenheight / 4.0f);
		dlg.Append(&dim);

		GuiImage panel(4, 4, (GXColor){20, 22, 28, 255});
		panel.SetScaleX(500.0f / 4.0f); panel.SetScaleY(336.0f / 4.0f);
		panel.SetAlignment(ALIGN_CENTRE, ALIGN_MIDDLE);
		dlg.Append(&panel);

		GuiImage bar(4, 4, acc);
		bar.SetScaleX(500.0f / 4.0f); bar.SetScaleY(6.0f / 4.0f);
		bar.SetAlignment(ALIGN_CENTRE, ALIGN_MIDDLE); bar.SetPosition(0, -165);
		dlg.Append(&bar);

		GuiText hdr("Wii Tube 1.1.1 Hub", 20, (GXColor){255, 255, 255, 255});
		hdr.SetAlignment(ALIGN_CENTRE, ALIGN_MIDDLE); hdr.SetPosition(-18, -134);
		dlg.Append(&hdr);
		static const GXColor kSw[5] = {{56,118,210,255},{214,44,44,255},{38,166,104,255},{142,78,210,255},{218,165,32,255}};
		GuiImage *swImgs[5];
		for(int si = 0; si < 5; si++) {
			swImgs[si] = new GuiImage(4, 4, kSw[si]);
			swImgs[si]->SetScaleX(12.0f / 4.0f); swImgs[si]->SetScaleY(12.0f / 4.0f);
			swImgs[si]->SetAlignment(ALIGN_CENTRE, ALIGN_MIDDLE);
			swImgs[si]->SetPosition(112 + si * 18, -134);
			dlg.Append(swImgs[si]);
		}

		char thLbl[48], sbLbl[36], apLbl[36], ccLbl[36], qLbl[36], miniLbl[64];
		static const char *const qNames[4] = {"144p", "240p", "360p", "480p"};
		int qi = (WiiSettings.ytQuality >= 0 && WiiSettings.ytQuality < 4) ? WiiSettings.ytQuality : 2;
		snprintf(thLbl, sizeof(thLbl), "Accent: %s", wt_accent_name());
		snprintf(sbLbl, sizeof(sbLbl), "SponsorBlock: %s", WiiSettings.ytSponsorBlock ? "ON" : "OFF");
		snprintf(apLbl, sizeof(apLbl), "Auto-Play: %s", WiiSettings.ytAutoPlay ? "ON" : "OFF");
		snprintf(ccLbl, sizeof(ccLbl), "Auto-CC: %s", WiiSettings.ytCaptionsEnabled ? "ON" : "OFF");
		snprintf(qLbl, sizeof(qLbl), "Quality: %s", qNames[qi]);
		snprintf(miniLbl, sizeof(miniLbl), "Last: %.26s", g_miniActive && g_miniTitle[0] ? g_miniTitle : "(none)");

		const char *labels[10] = {
			thLbl,
			sbLbl,
			apLbl,
			ccLbl,
			qLbl,
			"Subs & Notifications",
			"Manage Playlists",
			"Server Health & Live URL",
			"Watch/Search History",
			"Enable Comments"
		};

		GuiButton *btns[10]; GuiImage *bgs[10]; GuiImage *bgOs[10]; GuiText *txts[10];
		for(int i = 0; i < 10; i++)
		{
			int col = i % 2, row = i / 2;
			bgs[i] = new GuiImage(4, 4, i == 0 ? acc : (GXColor){46, 50, 62, 255});
			bgs[i]->SetScaleX(224.0f / 4.0f); bgs[i]->SetScaleY(32.0f / 4.0f);
			bgOs[i] = new GuiImage(4, 4, i == 0 ? accOver : (GXColor){88, 96, 116, 255});
			bgOs[i]->SetScaleX(224.0f / 4.0f); bgOs[i]->SetScaleY(32.0f / 4.0f);
			txts[i] = new GuiText(labels[i], 13, (GXColor){255, 255, 255, 255});
			txts[i]->SetMaxWidth(210);
			btns[i] = new GuiButton(224, 32);
			btns[i]->SetAlignment(ALIGN_CENTRE, ALIGN_MIDDLE);
			btns[i]->SetPosition((col == 0 ? -118 : 118), -94 + row * 39);
			btns[i]->SetImage(bgs[i]); btns[i]->SetImageOver(bgOs[i]);
			btns[i]->SetLabel(txts[i]); btns[i]->SetTrigger(trigA);
			dlg.Append(btns[i]);
		}

		GuiImage clrBg(4, 4, (GXColor){90, 42, 42, 255}); clrBg.SetScaleX(132.0f / 4.0f); clrBg.SetScaleY(28.0f / 4.0f);
		GuiImage clrBgO(4, 4, (GXColor){140, 62, 62, 255}); clrBgO.SetScaleX(132.0f / 4.0f); clrBgO.SetScaleY(28.0f / 4.0f);
		GuiText clrTxt("Clear Cache", 11, (GXColor){255, 235, 235, 255});
		GuiButton clrBtn(132, 28);
		clrBtn.SetAlignment(ALIGN_CENTRE, ALIGN_MIDDLE); clrBtn.SetPosition(-156, 114);
		clrBtn.SetImage(&clrBg); clrBtn.SetImageOver(&clrBgO); clrBtn.SetLabel(&clrTxt); clrBtn.SetTrigger(trigA);
		dlg.Append(&clrBtn);

		GuiImage wlHBg(4, 4, wt_accent_color()); wlHBg.SetScaleX(132.0f / 4.0f); wlHBg.SetScaleY(28.0f / 4.0f);
		GuiImage wlHBgO(4, 4, accOver); wlHBgO.SetScaleX(132.0f / 4.0f); wlHBgO.SetScaleY(28.0f / 4.0f);
		GuiText wlHTxt("Watch Later", 11, (GXColor){255, 255, 255, 255});
		GuiButton wlHBtn(132, 28);
		wlHBtn.SetAlignment(ALIGN_CENTRE, ALIGN_MIDDLE); wlHBtn.SetPosition(-8, 114);
		wlHBtn.SetImage(&wlHBg); wlHBtn.SetImageOver(&wlHBgO); wlHBtn.SetLabel(&wlHTxt); wlHBtn.SetTrigger(trigA);
		dlg.Append(&wlHBtn);

		GuiImage miniBg(4, 4, (GXColor){42, 48, 60, 255}); miniBg.SetScaleX(160.0f / 4.0f); miniBg.SetScaleY(28.0f / 4.0f);
		GuiImage miniBgO(4, 4, (GXColor){78, 90, 112, 255}); miniBgO.SetScaleX(160.0f / 4.0f); miniBgO.SetScaleY(28.0f / 4.0f);
		GuiText miniTxt(miniLbl, 10, (GXColor){215, 228, 250, 255});
		miniTxt.SetMaxWidth(148);
		GuiButton miniBtn(160, 28);
		miniBtn.SetAlignment(ALIGN_CENTRE, ALIGN_MIDDLE); miniBtn.SetPosition(150, 114);
		miniBtn.SetImage(&miniBg); miniBtn.SetImageOver(&miniBgO); miniBtn.SetLabel(&miniTxt); miniBtn.SetTrigger(trigA);
		dlg.Append(&miniBtn);

		GuiText cTxt("Close (B)", 14, (GXColor){210, 214, 224, 255});
		GuiButton cBtn(180, 28);
		cBtn.SetAlignment(ALIGN_CENTRE, ALIGN_MIDDLE); cBtn.SetPosition(0, 146);
		cBtn.SetLabel(&cTxt); cBtn.SetTrigger(trigA); cBtn.SetTrigger(trigB);
		dlg.Append(&cBtn);

		SuspendGui(); mainWindow->Append(&dlg); ResumeGui();
		int act = 0;
		while(act == 0 && !guiShutdown)
		{
			usleep(THREAD_SLEEP);
			if(cBtn.GetState() == STATE_CLICKED) act = 99;
			else if(clrBtn.GetState() == STATE_CLICKED) act = 98;
			else if(wlHBtn.GetState() == STATE_CLICKED) act = 96;
			else if(miniBtn.GetState() == STATE_CLICKED) act = 97;
			else
				for(int i = 0; i < 10; i++)
					if(btns[i]->GetState() == STATE_CLICKED) { act = i + 1; break; }
		}
		SuspendGui(); mainWindow->Remove(&dlg); ResumeGui();
		for(int i = 0; i < 10; i++) { delete btns[i]; delete txts[i]; delete bgOs[i]; delete bgs[i]; }
		for(int si = 0; si < 5; si++) delete swImgs[si];

		if(act == 99) done = true;
		else if(act == 98) ClearWiiTubeTempCaches();
		else if(act == 96)
		{
			if(!YouTubeOAuthIsSignedIn()) ErrorPrompt("Sign in to open Watch Later.");
			else {
				char wlId[64] = {0}, wlErr[128] = {0};
				ShowAction("Opening Watch Later...");
				bool ok = YouTubeOAuthEnsureWatchLaterPlaylist(wlId, sizeof(wlId), wlErr, sizeof(wlErr));
				YTVideoCard wcards[18];
				int wcnt = (ok && wlId[0]) ? YouTubeOAuthGetPlaylistVideos(wlId, wcards, 18) : 0;
				CancelAction();
				if(wcnt > 0) {
					char wvid[32] = {0}, wtitle[128] = {0};
					ShowYouTubeCardGrid("Watch Later", NULL, wcards, wcnt, wvid, sizeof(wvid), wtitle, sizeof(wtitle), 0, NULL);
				}
				else ErrorPrompt(wlErr[0] ? wlErr : "Watch Later playlist is empty.");
			}
		}
		else if(act == 97)
		{
			if(g_miniActive && g_miniVidId[0])
			{
				int rp = YouTubeGetResumePos(g_miniVidId);
				char mm[220];
				snprintf(mm, sizeof(mm), "%s\nID: %s\nSaved Pos: %d:%02d", g_miniTitle, g_miniVidId, rp / 60, rp % 60);
				InfoPrompt("Last Played (Mini-Player)", mm);
			}
			else InfoPrompt("Last Played", "No recent YouTube video played yet.");
		}
		else if(act == 1) WiiSettings.ytThemeAccent = (WiiSettings.ytThemeAccent + 1) % 5;
		else if(act == 2) WiiSettings.ytSponsorBlock = !WiiSettings.ytSponsorBlock;
		else if(act == 3) WiiSettings.ytAutoPlay = !WiiSettings.ytAutoPlay;
		else if(act == 4) WiiSettings.ytCaptionsEnabled = !WiiSettings.ytCaptionsEnabled;
		else if(act == 5) WiiSettings.ytQuality = (WiiSettings.ytQuality + 1) % 4;
		else if(act == 6)
		{
			char schId[32] = {0}, schTitle[64] = {0};
			if(ShowSubscribedChannelsDialog(schId, sizeof(schId), schTitle, sizeof(schTitle)) && schId[0])
			{
				char cvid[32] = {0}, ctitle[128] = {0};
				if(ShowYouTubeChannelPage(schId, NULL, cvid, sizeof(cvid), ctitle, sizeof(ctitle)) && cvid[0]) PlayYouTubeVideoById(cvid, ctitle);
			}
		}
		else if(act == 7) ShowPlaylistManagerDialog();
		else if(act == 8) ShowBackendHealthDialog();
		else if(act == 9) ShowHistoryManagerDialog();
		else if(act == 10) ShowForceSslAuthDialog();
	}
}

static bool ShowQuickSearchDialog(char *outQuery, size_t outCap)
{
	if(!outQuery || outCap < 2) return false;
	char qbuf[96] = {0};
	char recents[6][96];
	int rc = YouTubeLoadSearchHistory(recents, 6);
	char sugs[8][64];
	int sc = 0;
	bool symMode = false;
	bool needSuggest = false;

	static const char *const alphaKeys[28] = {
		"A","B","C","D","E","F","G",
		"H","I","J","K","L","M","N",
		"O","P","Q","R","S","T","U",
		"V","W","X","Y","Z","-","'"
	};
	static const char *const numKeys[28] = {
		"1","2","3","4","5","6","7",
		"8","9","0","@","#","$","%",
		"&","*","(",")","+","=","/",
		".",",","!","?",":","_"," "
	};
	static const char *const catChips[6] = {
		"Gaming", "Music", "News", "Sports", "Tech", "Wii Homebrew"
	};
	/* Persistent opaque backdrop stops flickering back to WiiTube on every keypress! */
	GuiImage outerBg(4, 4, (GXColor){14, 14, 16, 255});
	outerBg.SetScaleX((float)screenwidth / 4.0f); outerBg.SetScaleY((float)screenheight / 4.0f);
	SuspendGui(); mainWindow->Append(&outerBg); ResumeGui();
	bool qsResult = false;

	while(!guiShutdown)
	{
		if(needSuggest)
		{
			needSuggest = false;
			if(strlen(qbuf) >= 1)
				sc = YouTubeFetchSearchSuggestions(qbuf, sugs, 8);
			else
				sc = 0;
		}

		GuiWindow dlg(screenwidth, screenheight);
		GuiImage bg(4, 4, (GXColor){14, 14, 16, 255});
		bg.SetScaleX((float)screenwidth / 4.0f); bg.SetScaleY((float)screenheight / 4.0f);
		dlg.Append(&bg);

		/* Top rounded-style search pill */
		GuiImage pill(4, 4, (GXColor){44, 44, 48, 255});
		pill.SetScaleX(420.0f / 4.0f); pill.SetScaleY(38.0f / 4.0f);
		pill.SetAlignment(ALIGN_LEFT, ALIGN_TOP); pill.SetPosition(76, 36);
		dlg.Append(&pill);

		GuiText qTxt(qbuf[0] ? qbuf : "Search YouTube...", 19, qbuf[0] ? (GXColor){255, 255, 255, 255} : (GXColor){155, 155, 162, 255});
		qTxt.SetAlignment(ALIGN_LEFT, ALIGN_TOP); qTxt.SetPosition(92, 44); qTxt.SetMaxWidth(392);
		dlg.Append(&qTxt);

		/* Circular-style Back button on far left */
		GuiImage bkBg(4, 4, (GXColor){56, 56, 62, 255}); bkBg.SetScaleX(38.0f / 4.0f); bkBg.SetScaleY(38.0f / 4.0f);
		GuiImage bkBgO(4, 4, (GXColor){96, 96, 108, 255}); bkBgO.SetScaleX(38.0f / 4.0f); bkBgO.SetScaleY(38.0f / 4.0f);
		GuiText bkTxt("<-", 15, (GXColor){255, 255, 255, 255});
		GuiButton bkBtn(38, 38);
		bkBtn.SetAlignment(ALIGN_LEFT, ALIGN_TOP); bkBtn.SetPosition(18, 224);
		bkBtn.SetImage(&bkBg); bkBtn.SetImageOver(&bkBgO); bkBtn.SetLabel(&bkTxt); bkBtn.SetTrigger(trigA); bkBtn.SetTrigger(trigB);
		dlg.Append(&bkBtn);

		/* Left column: live suggestions -> recent searches -> category chips fallback */
		bool useSugs = (qbuf[0] && sc > 0);
		bool useCats = (!useSugs && rc <= 0);
		int listCnt = useSugs ? sc : (useCats ? 6 : rc);
		if(listCnt > 8) listCnt = 8;
		char listHdrBuf[32];
		snprintf(listHdrBuf, sizeof(listHdrBuf), useSugs ? "Suggestions (1/1)" : (useCats ? "Categories" : "Recent Searches"));
		GuiText listHdr(listHdrBuf, 11, (GXColor){150, 158, 175, 255});
		listHdr.SetAlignment(ALIGN_LEFT, ALIGN_TOP); listHdr.SetPosition(78, 82);
		dlg.Append(&listHdr);
		GuiButton *lBtns[8] = {NULL}; GuiImage *lBgs[8] = {NULL}; GuiImage *lBgOs[8] = {NULL}; GuiText *lTxts[8] = {NULL};
		for(int i = 0; i < listCnt; i++)
		{
			const char *item = useSugs ? sugs[i] : (useCats ? catChips[i] : recents[i]);
			lBgs[i] = new GuiImage(4, 4, (GXColor){18, 18, 22, 255}); lBgs[i]->SetScaleX(218.0f / 4.0f); lBgs[i]->SetScaleY(32.0f / 4.0f);
			lBgOs[i] = new GuiImage(4, 4, (GXColor){56, 56, 66, 255}); lBgOs[i]->SetScaleX(218.0f / 4.0f); lBgOs[i]->SetScaleY(32.0f / 4.0f);
			lTxts[i] = new GuiText(item, 14, (GXColor){236, 236, 240, 255});
			lTxts[i]->SetAlignment(ALIGN_LEFT, ALIGN_MIDDLE); lTxts[i]->SetPosition(8, 0); lTxts[i]->SetMaxWidth(202);
			lBtns[i] = new GuiButton(218, 32);
			lBtns[i]->SetAlignment(ALIGN_LEFT, ALIGN_TOP); lBtns[i]->SetPosition(74, 98 + i * 38);
			lBtns[i]->SetImage(lBgs[i]); lBtns[i]->SetImageOver(lBgOs[i]); lBtns[i]->SetLabel(lTxts[i]); lBtns[i]->SetTrigger(trigA);
			dlg.Append(lBtns[i]);
		}

		/* Right column: 7x4 YouTube TV Keyboard */
		int kx0 = 310, ky0 = 104, kw = 32, kh = 32, kgap = 4;
		GuiButton *kBtns[28]; GuiImage *kBgs[28]; GuiImage *kBgOs[28]; GuiText *kTxts[28];
		for(int i = 0; i < 28; i++)
		{
			int col = i % 7, row = i / 7;
			const char *kl = symMode ? numKeys[i] : alphaKeys[i];
			kBgs[i] = new GuiImage(4, 4, (GXColor){24, 24, 28, 255}); kBgs[i]->SetScaleX((float)kw / 4.0f); kBgs[i]->SetScaleY((float)kh / 4.0f);
			kBgOs[i] = new GuiImage(4, 4, (GXColor){78, 78, 90, 255}); kBgOs[i]->SetScaleX((float)kw / 4.0f); kBgOs[i]->SetScaleY((float)kh / 4.0f);
			kTxts[i] = new GuiText(kl, 15, (GXColor){240, 240, 245, 255});
			kBtns[i] = new GuiButton(kw, kh);
			kBtns[i]->SetAlignment(ALIGN_LEFT, ALIGN_TOP);
			kBtns[i]->SetPosition(kx0 + col * (kw + kgap), ky0 + row * (kh + kgap));
			kBtns[i]->SetImage(kBgs[i]); kBtns[i]->SetImageOver(kBgOs[i]); kBtns[i]->SetLabel(kTxts[i]); kBtns[i]->SetTrigger(trigA);
			dlg.Append(kBtns[i]);
		}

		/* Side keys: Backspace & &123 / ABC & Hub */
		int sx = kx0 + 7 * (kw + kgap) + 4;
		GuiImage bsBg(4, 4, (GXColor){44, 44, 50, 255}); bsBg.SetScaleX(48.0f / 4.0f); bsBg.SetScaleY(32.0f / 4.0f);
		GuiImage bsBgO(4, 4, (GXColor){88, 88, 100, 255}); bsBgO.SetScaleX(48.0f / 4.0f); bsBgO.SetScaleY(32.0f / 4.0f);
		GuiText bsTxt("DEL", 12, (GXColor){255, 255, 255, 255});
		GuiButton bsBtn(48, 32); bsBtn.SetAlignment(ALIGN_LEFT, ALIGN_TOP); bsBtn.SetPosition(sx, ky0);
		bsBtn.SetImage(&bsBg); bsBtn.SetImageOver(&bsBgO); bsBtn.SetLabel(&bsTxt); bsBtn.SetTrigger(trigA);
		dlg.Append(&bsBtn);

		GuiImage symBg(4, 4, (GXColor){44, 44, 50, 255}); symBg.SetScaleX(48.0f / 4.0f); symBg.SetScaleY(32.0f / 4.0f);
		GuiImage symBgO(4, 4, (GXColor){88, 88, 100, 255}); symBgO.SetScaleX(48.0f / 4.0f); symBgO.SetScaleY(32.0f / 4.0f);
		GuiText symTxt(symMode ? "ABC" : "&123", 11, (GXColor){255, 255, 255, 255});
		GuiButton symBtn(48, 32); symBtn.SetAlignment(ALIGN_LEFT, ALIGN_TOP); symBtn.SetPosition(sx, ky0 + (kh + kgap));
		symBtn.SetImage(&symBg); symBtn.SetImageOver(&symBgO); symBtn.SetLabel(&symTxt); symBtn.SetTrigger(trigA);
		dlg.Append(&symBtn);

		GuiImage hubBg(4, 4, wt_accent_color()); hubBg.SetScaleX(48.0f / 4.0f); hubBg.SetScaleY(32.0f / 4.0f);
		GuiImage hubBgO(4, 4, (GXColor){100, 120, 160, 255}); hubBgO.SetScaleX(48.0f / 4.0f); hubBgO.SetScaleY(32.0f / 4.0f);
		GuiText hubTxt("HUB", 11, (GXColor){255, 255, 255, 255});
		GuiButton hubBtn(48, 32); hubBtn.SetAlignment(ALIGN_LEFT, ALIGN_TOP); hubBtn.SetPosition(sx, ky0 + 2 * (kh + kgap));
		hubBtn.SetImage(&hubBg); hubBtn.SetImageOver(&hubBgO); hubBtn.SetLabel(&hubTxt); hubBtn.SetTrigger(trigA);
		dlg.Append(&hubBtn);

		/* Bottom action bar: SPACE | CLEAR | SEARCH */
		int by = ky0 + 4 * (kh + kgap) + 8;
		GuiImage spBg(4, 4, (GXColor){64, 64, 70, 255}); spBg.SetScaleX(80.0f / 4.0f); spBg.SetScaleY(32.0f / 4.0f);
		GuiImage spBgO(4, 4, (GXColor){110, 110, 120, 255}); spBgO.SetScaleX(80.0f / 4.0f); spBgO.SetScaleY(32.0f / 4.0f);
		GuiText spTxt("SPACE", 12, (GXColor){255, 255, 255, 255});
		GuiButton spBtn(80, 32); spBtn.SetAlignment(ALIGN_LEFT, ALIGN_TOP); spBtn.SetPosition(kx0, by);
		spBtn.SetImage(&spBg); spBtn.SetImageOver(&spBgO); spBtn.SetLabel(&spTxt); spBtn.SetTrigger(trigA);
		dlg.Append(&spBtn);

		GuiImage clBg(4, 4, (GXColor){64, 64, 70, 255}); clBg.SetScaleX(80.0f / 4.0f); clBg.SetScaleY(32.0f / 4.0f);
		GuiImage clBgO(4, 4, (GXColor){110, 110, 120, 255}); clBgO.SetScaleX(80.0f / 4.0f); clBgO.SetScaleY(32.0f / 4.0f);
		GuiText clTxt("CLEAR", 12, (GXColor){255, 255, 255, 255});
		GuiButton clBtn(80, 32); clBtn.SetAlignment(ALIGN_LEFT, ALIGN_TOP); clBtn.SetPosition(kx0 + 86, by);
		clBtn.SetImage(&clBg); clBtn.SetImageOver(&clBgO); clBtn.SetLabel(&clTxt); clBtn.SetTrigger(trigA);
		dlg.Append(&clBtn);

		GuiImage srBg(4, 4, (GXColor){88, 88, 96, 255}); srBg.SetScaleX(94.0f / 4.0f); srBg.SetScaleY(32.0f / 4.0f);
		GuiImage srBgO(4, 4, wt_accent_color()); srBgO.SetScaleX(94.0f / 4.0f); srBgO.SetScaleY(32.0f / 4.0f);
		GuiText srTxt("SEARCH", 12, (GXColor){255, 255, 255, 255});
		GuiButton srBtn(94, 32); srBtn.SetAlignment(ALIGN_LEFT, ALIGN_TOP); srBtn.SetPosition(kx0 + 172, by);
		srBtn.SetImage(&srBg); srBtn.SetImageOver(&srBgO); srBtn.SetLabel(&srTxt); srBtn.SetTrigger(trigA);
		dlg.Append(&srBtn);

		SuspendGui(); mainWindow->Append(&dlg); ResumeGui();
		int act = 0; int pick = -1;
		while(act == 0 && !guiShutdown)
		{
			usleep(THREAD_SLEEP);
			if(bkBtn.GetState() == STATE_CLICKED) act = -1;
			else if(bsBtn.GetState() == STATE_CLICKED) act = 1;
			else if(symBtn.GetState() == STATE_CLICKED) act = 2;
			else if(spBtn.GetState() == STATE_CLICKED) act = 3;
			else if(clBtn.GetState() == STATE_CLICKED) act = 4;
			else if(srBtn.GetState() == STATE_CLICKED) act = 5;
			else if(hubBtn.GetState() == STATE_CLICKED) act = 6;
			else
			{
				for(int i = 0; i < 28; i++)
					if(kBtns[i]->GetState() == STATE_CLICKED) { act = 10; pick = i; break; }
				if(act == 0)
					for(int i = 0; i < listCnt; i++)
						if(lBtns[i] && lBtns[i]->GetState() == STATE_CLICKED) { act = 20; pick = i; break; }
			}
		}
		SuspendGui(); mainWindow->Remove(&dlg); ResumeGui();
		for(int i = 0; i < 28; i++) { delete kBtns[i]; delete kTxts[i]; delete kBgOs[i]; delete kBgs[i]; }
		for(int i = 0; i < listCnt; i++) { delete lBtns[i]; delete lTxts[i]; delete lBgOs[i]; delete lBgs[i]; }

		if(act == -1) { qsResult = false; break; }
		else if(act == 1) { size_t len = strlen(qbuf); if(len > 0) { qbuf[len - 1] = 0; needSuggest = true; } }
		else if(act == 2) symMode = !symMode;
		else if(act == 3) { size_t len = strlen(qbuf); if(len + 1 < sizeof(qbuf)) { qbuf[len] = ' '; qbuf[len + 1] = 0; needSuggest = true; } }
		else if(act == 4) { qbuf[0] = 0; sc = 0; }
		else if(act == 5) { if(qbuf[0]) { snprintf(outQuery, outCap, "%s", qbuf); qsResult = true; break; } }
		else if(act == 6) ShowWiiTubeHubDialog();
		else if(act == 10 && pick >= 0 && pick < 28)
		{
			const char *kl = symMode ? numKeys[pick] : alphaKeys[pick];
			size_t len = strlen(qbuf);
			if(len + strlen(kl) < sizeof(qbuf))
			{
				char ch = kl[0];
				if(!symMode && ch >= 'A' && ch <= 'Z') ch = (char)(ch + 32);
				qbuf[len] = ch;
				qbuf[len + 1] = 0;
				needSuggest = true;
			}
		}
		else if(act == 20 && pick >= 0 && pick < listCnt)
		{
			const char *item = useSugs ? sugs[pick] : (useCats ? catChips[pick] : recents[pick]);
			snprintf(outQuery, outCap, "%s", item);
			qsResult = true;
			break;
		}
	}
	SuspendGui(); mainWindow->Remove(&outerBg); ResumeGui();
	return qsResult;
}

static void ShowHistoryManagerDialog()
{
	bool done = false;
	while(!done && !guiShutdown)
	{
		char wids[8][16];
		char wtitles[8][96];
		char searches[8][96];
		int wc = YouTubeLoadWatchHistory(wids, wtitles, 8);
		int sc = YouTubeLoadSearchHistory(searches, 8);

		char body[1024];
		int pos = 0;
		pos += snprintf(body + pos, sizeof(body) - pos, "Recent Videos (%d):\n", wc);
		if(wc == 0) pos += snprintf(body + pos, sizeof(body) - pos, "  (none yet)\n");
		for(int k = 0; k < wc && k < 6 && pos < (int)sizeof(body) - 56; k++)
			pos += snprintf(body + pos, sizeof(body) - pos, "  - %.42s\n", wtitles[k]);
		pos += snprintf(body + pos, sizeof(body) - pos, "\nRecent Searches (%d):\n", sc);
		if(sc == 0) pos += snprintf(body + pos, sizeof(body) - pos, "  (none yet)");
		for(int k = 0; k < sc && k < 6 && pos < (int)sizeof(body) - 56; k++)
			pos += snprintf(body + pos, sizeof(body) - pos, "  - %.42s\n", searches[k]);

		GuiWindow dlg(screenwidth, screenheight);
		GuiImage dim(4, 4, (GXColor){0, 0, 0, 200});
		dim.SetScaleX((float)screenwidth / 4.0f); dim.SetScaleY((float)screenheight / 4.0f);
		dlg.Append(&dim);

		GuiImage panel(4, 4, (GXColor){22, 24, 30, 255});
		panel.SetScaleX(540.0f / 4.0f); panel.SetScaleY(380.0f / 4.0f);
		panel.SetAlignment(ALIGN_CENTRE, ALIGN_MIDDLE);
		dlg.Append(&panel);

		GuiText hdr("Watch & Search History", 19, (GXColor){255, 255, 255, 255});
		hdr.SetAlignment(ALIGN_CENTRE, ALIGN_MIDDLE); hdr.SetPosition(0, -158);
		dlg.Append(&hdr);

		GuiText txt(body, 12, (GXColor){225, 230, 242, 255});
		txt.SetAlignment(ALIGN_LEFT, ALIGN_TOP);
		txt.SetPosition((screenwidth - 492) / 2, (screenheight - 380) / 2 + 56);
		txt.SetWrap(true, 492);
		dlg.Append(&txt);

		GuiImage cwBg(4, 4, (GXColor){88, 44, 44, 255}); cwBg.SetScaleX(158.0f / 4.0f); cwBg.SetScaleY(34.0f / 4.0f);
		GuiImage cwBgO(4, 4, (GXColor){132, 62, 62, 255}); cwBgO.SetScaleX(158.0f / 4.0f); cwBgO.SetScaleY(34.0f / 4.0f);
		GuiText cwTxt("Clear Watch", 14, (GXColor){255, 255, 255, 255});
		GuiButton cwBtn(158, 34);
		cwBtn.SetAlignment(ALIGN_CENTRE, ALIGN_MIDDLE); cwBtn.SetPosition(-170, 152);
		cwBtn.SetImage(&cwBg); cwBtn.SetImageOver(&cwBgO); cwBtn.SetLabel(&cwTxt); cwBtn.SetTrigger(trigA);
		dlg.Append(&cwBtn);

		GuiImage csBg(4, 4, (GXColor){88, 60, 44, 255}); csBg.SetScaleX(158.0f / 4.0f); csBg.SetScaleY(34.0f / 4.0f);
		GuiImage csBgO(4, 4, (GXColor){132, 86, 62, 255}); csBgO.SetScaleX(158.0f / 4.0f); csBgO.SetScaleY(34.0f / 4.0f);
		GuiText csTxt("Clear Search", 14, (GXColor){255, 255, 255, 255});
		GuiButton csBtn(158, 34);
		csBtn.SetAlignment(ALIGN_CENTRE, ALIGN_MIDDLE); csBtn.SetPosition(0, 152);
		csBtn.SetImage(&csBg); csBtn.SetImageOver(&csBgO); csBtn.SetLabel(&csTxt); csBtn.SetTrigger(trigA);
		dlg.Append(&csBtn);

		GuiImage clBg(4, 4, (GXColor){52, 56, 68, 255}); clBg.SetScaleX(158.0f / 4.0f); clBg.SetScaleY(34.0f / 4.0f);
		GuiImage clBgO(4, 4, (GXColor){90, 96, 114, 255}); clBgO.SetScaleX(158.0f / 4.0f); clBgO.SetScaleY(34.0f / 4.0f);
		GuiText clTxt("Close (B)", 14, (GXColor){255, 255, 255, 255});
		GuiButton clBtn(158, 34);
		clBtn.SetAlignment(ALIGN_CENTRE, ALIGN_MIDDLE); clBtn.SetPosition(170, 152);
		clBtn.SetImage(&clBg); clBtn.SetImageOver(&clBgO); clBtn.SetLabel(&clTxt); clBtn.SetTrigger(trigA); clBtn.SetTrigger(trigB);
		dlg.Append(&clBtn);

		SuspendGui(); mainWindow->Append(&dlg); ResumeGui();
		int act = 0;
		while(act == 0 && !guiShutdown)
		{
			usleep(THREAD_SLEEP);
			if(clBtn.GetState() == STATE_CLICKED) act = 1;
			else if(cwBtn.GetState() == STATE_CLICKED) act = 2;
			else if(csBtn.GetState() == STATE_CLICKED) act = 3;
		}
		SuspendGui(); mainWindow->Remove(&dlg); ResumeGui();

		if(act == 1) done = true;
		else if(act == 2)
		{
			if(WindowPrompt("Clear Watch History", "Delete all saved watch history?", "Yes", "No") == 1)
				YouTubeClearWatchHistory();
		}
		else if(act == 3)
		{
			if(WindowPrompt("Clear Search History", "Delete all saved search history?", "Yes", "No") == 1)
				YouTubeClearSearchHistory();
		}
	}
}

static void ShowAddToPlaylistDialog(const char *videoId)
{
	if(!videoId || strlen(videoId) != 11) return;
	if(!YouTubeOAuthIsSignedIn())
	{
		ErrorPrompt("Sign in with Google OAuth to save to playlists.");
		return;
	}
	YTPlaylistItem pls[12];
	ShowAction("Loading playlists...");
	int pcnt = YouTubeOAuthListMyPlaylists(pls, 12);
	CancelAction();
	if(pcnt <= 0)
	{
		ErrorPrompt("No playlists found (or sign out & in again).");
		return;
	}

	int page = 0;
	int pages = (pcnt + 5) / 6;
	int chosen = -1;
	bool done = false;
	while(!done && !guiShutdown)
	{
		int start = page * 6;
		int showN = pcnt - start;
		if(showN > 6) showN = 6;

		GuiWindow pDlg(screenwidth, screenheight);
		GuiImage pDim(4, 4, (GXColor){0, 0, 0, 195});
		pDim.SetScaleX((float)screenwidth / 4.0f); pDim.SetScaleY((float)screenheight / 4.0f);
		pDlg.Append(&pDim);

		GuiImage pPan(4, 4, (GXColor){24, 24, 28, 255});
		pPan.SetScaleX(440.0f / 4.0f); pPan.SetScaleY(346.0f / 4.0f);
		pPan.SetAlignment(ALIGN_CENTRE, ALIGN_MIDDLE);
		pDlg.Append(&pPan);

		char hdr[64];
		if(pages > 1) snprintf(hdr, sizeof(hdr), "Save to Playlist (%d/%d)", page + 1, pages);
		else snprintf(hdr, sizeof(hdr), "Save to Playlist");
		GuiText pHdr(hdr, 18, (GXColor){255, 255, 255, 255});
		pHdr.SetAlignment(ALIGN_CENTRE, ALIGN_MIDDLE); pHdr.SetPosition(0, -144);
		pDlg.Append(&pHdr);

		GuiButton *pBtn[6] = {NULL}; GuiImage *pBg[6] = {NULL}; GuiImage *pBgO[6] = {NULL}; GuiText *pTxt[6] = {NULL};
		for(int i = 0; i < showN; i++)
		{
			pBg[i] = new GuiImage(4, 4, (GXColor){48, 52, 62, 255}); pBg[i]->SetScaleX(380.0f / 4.0f); pBg[i]->SetScaleY(32.0f / 4.0f);
			pBgO[i] = new GuiImage(4, 4, (GXColor){90, 96, 112, 255}); pBgO[i]->SetScaleX(380.0f / 4.0f); pBgO[i]->SetScaleY(32.0f / 4.0f);
			pTxt[i] = new GuiText(pls[start + i].title, 14, (GXColor){255, 255, 255, 255});
			pTxt[i]->SetMaxWidth(360);
			pBtn[i] = new GuiButton(380, 32); pBtn[i]->SetAlignment(ALIGN_CENTRE, ALIGN_MIDDLE); pBtn[i]->SetPosition(0, -96 + i * 38);
			pBtn[i]->SetImage(pBg[i]); pBtn[i]->SetImageOver(pBgO[i]); pBtn[i]->SetLabel(pTxt[i]); pBtn[i]->SetTrigger(trigA);
			pDlg.Append(pBtn[i]);
		}

		GuiImage pvBg(4, 4, (GXColor){44, 48, 58, 255}); pvBg.SetScaleX(76.0f / 4.0f); pvBg.SetScaleY(28.0f / 4.0f);
		GuiImage pvBgO(4, 4, (GXColor){84, 90, 108, 255}); pvBgO.SetScaleX(76.0f / 4.0f); pvBgO.SetScaleY(28.0f / 4.0f);
		GuiText pvTxt("< Prev", 13, (GXColor){255, 255, 255, 255});
		GuiButton pvBtn(76, 28);
		pvBtn.SetAlignment(ALIGN_CENTRE, ALIGN_MIDDLE); pvBtn.SetPosition(-146, 144);
		pvBtn.SetImage(&pvBg); pvBtn.SetImageOver(&pvBgO); pvBtn.SetLabel(&pvTxt); pvBtn.SetTrigger(trigA); pvBtn.SetTrigger(trigLeft); pvBtn.SetTrigger(trigMinus);
		if(pages > 1) pDlg.Append(&pvBtn);

		GuiImage nxBg(4, 4, (GXColor){44, 48, 58, 255}); nxBg.SetScaleX(76.0f / 4.0f); nxBg.SetScaleY(28.0f / 4.0f);
		GuiImage nxBgO(4, 4, (GXColor){84, 90, 108, 255}); nxBgO.SetScaleX(76.0f / 4.0f); nxBgO.SetScaleY(28.0f / 4.0f);
		GuiText nxTxt("Next >", 13, (GXColor){255, 255, 255, 255});
		GuiButton nxBtn(76, 28);
		nxBtn.SetAlignment(ALIGN_CENTRE, ALIGN_MIDDLE); nxBtn.SetPosition(146, 144);
		nxBtn.SetImage(&nxBg); nxBtn.SetImageOver(&nxBgO); nxBtn.SetLabel(&nxTxt); nxBtn.SetTrigger(trigA); nxBtn.SetTrigger(trigRight); nxBtn.SetTrigger(trigPlus);
		if(pages > 1) pDlg.Append(&nxBtn);

		GuiText pCanTxt("Cancel (B)", 14, (GXColor){210, 214, 224, 255});
		GuiButton pCanBtn(140, 28);
		pCanBtn.SetAlignment(ALIGN_CENTRE, ALIGN_MIDDLE); pCanBtn.SetPosition(0, 144);
		pCanBtn.SetLabel(&pCanTxt); pCanBtn.SetTrigger(trigA); pCanBtn.SetTrigger(trigB);
		pDlg.Append(&pCanBtn);

		SuspendGui(); mainWindow->Append(&pDlg); ResumeGui();
		int pk = -1;
		while(pk == -1 && !guiShutdown)
		{
			usleep(THREAD_SLEEP);
			if(pCanBtn.GetState() == STATE_CLICKED) pk = -2;
			else if(pages > 1 && pvBtn.GetState() == STATE_CLICKED) pk = -3;
			else if(pages > 1 && nxBtn.GetState() == STATE_CLICKED) pk = -4;
			else
				for(int i = 0; i < showN; i++)
					if(pBtn[i]->GetState() == STATE_CLICKED) { pk = start + i; break; }
		}
		SuspendGui(); mainWindow->Remove(&pDlg); ResumeGui();
		for(int i = 0; i < showN; i++) { delete pBtn[i]; delete pBg[i]; delete pBgO[i]; delete pTxt[i]; }

		if(pk == -2) done = true;
		else if(pk == -3) page = (page + pages - 1) % pages;
		else if(pk == -4) page = (page + 1) % pages;
		else if(pk >= 0) { chosen = pk; done = true; }
	}

	if(chosen >= 0)
	{
		char perr[128] = {0};
		ShowAction("Adding to playlist...");
		bool ok = YouTubeOAuthAddToPlaylist(pls[chosen].id, videoId, perr, sizeof(perr));
		CancelAction();
		if(ok)
		{
			char msg[192];
			snprintf(msg, sizeof(msg), "Added to \"%s\"!", pls[chosen].title);
			InfoPrompt("Saved!", msg);
		}
		else ErrorPrompt(perr[0] ? perr : "Could not add to playlist.");
	}
}

static void ShowVideoCardOptionsDialog(const char *videoId, const char *title)
{
	if(!videoId || strlen(videoId) != 11) return;
	GuiWindow dlg(screenwidth, screenheight);
	GuiImage dim(4, 4, (GXColor){0, 0, 0, 190});
	dim.SetScaleX((float)screenwidth / 4.0f);
	dim.SetScaleY((float)screenheight / 4.0f);
	dlg.Append(&dim);

	int panelH = 310;
	GuiImage panel(4, 4, (GXColor){24, 24, 28, 255});
	panel.SetScaleX(480.0f / 4.0f);
	panel.SetScaleY((float)panelH / 4.0f);
	panel.SetAlignment(ALIGN_CENTRE, ALIGN_MIDDLE);
	dlg.Append(&panel);

	GuiText hdr("Video Options", 18, (GXColor){255, 255, 255, 255});
	hdr.SetAlignment(ALIGN_CENTRE, ALIGN_MIDDLE);
	hdr.SetPosition(0, -(panelH / 2 - 24));
	dlg.Append(&hdr);

	const char *labels[8] = {
		"See Description", "See Comments",
		"Like Video",      "Comment + Emoji",
		"Watch Later",     "Save to Playlist",
		"Video Info / ID", "Enable Comments"
	};
	GuiImage *bgs[8]; GuiImage *bgOs[8]; GuiText *txts[8]; GuiButton *btns[8];
	int startY = -(panelH / 2 - 68);
	for(int i = 0; i < 8; i++)
	{
		int col = i % 2;
		int row = i / 2;
		bgs[i] = new GuiImage(4, 4, (GXColor){48, 52, 62, 255});
		bgs[i]->SetScaleX(210.0f / 4.0f); bgs[i]->SetScaleY(38.0f / 4.0f);
		bgOs[i] = new GuiImage(4, 4, (GXColor){90, 96, 112, 255});
		bgOs[i]->SetScaleX(210.0f / 4.0f); bgOs[i]->SetScaleY(38.0f / 4.0f);
		txts[i] = new GuiText(labels[i], 14, (GXColor){255, 255, 255, 255});
		btns[i] = new GuiButton(210, 38);
		btns[i]->SetAlignment(ALIGN_CENTRE, ALIGN_MIDDLE);
		btns[i]->SetPosition((col == 0 ? -114 : 114), startY + row * 48);
		btns[i]->SetImage(bgs[i]); btns[i]->SetImageOver(bgOs[i]);
		btns[i]->SetLabel(txts[i]); btns[i]->SetTrigger(trigA);
		dlg.Append(btns[i]);
	}

	GuiText cTxt("Close (B)", 14, (GXColor){210, 214, 224, 255});
	GuiButton cBtn(180, 30);
	cBtn.SetAlignment(ALIGN_CENTRE, ALIGN_MIDDLE); cBtn.SetPosition(0, startY + 4 * 48 + 4);
	cBtn.SetLabel(&cTxt); cBtn.SetTrigger(trigA); cBtn.SetTrigger(trigB);
	dlg.Append(&cBtn);

	SuspendGui();
	mainWindow->Append(&dlg);
	ResumeGui();

	int act = 0;
	while(act == 0 && !guiShutdown)
	{
		usleep(THREAD_SLEEP);
		for(int i = 0; i < 8; i++)
			if(btns[i]->GetState() == STATE_CLICKED) { act = i + 1; break; }
		if(act == 0 && cBtn.GetState() == STATE_CLICKED) act = 99;
	}

	SuspendGui();
	mainWindow->Remove(&dlg);
	ResumeGui();
	for(int i = 0; i < 8; i++) { delete btns[i]; delete txts[i]; delete bgOs[i]; delete bgs[i]; }

	if(act == 1) ShowVideoDescriptionDialog(videoId, title);
	else if(act == 2) ShowVideoCommentsDialog(videoId, title);
	else if(act == 3) ShowVideoLikeAction(videoId);
	else if(act == 4) ShowVideoCommentAction(videoId);
	else if(act == 5)
	{
		if(!YouTubeOAuthIsSignedIn()) ErrorPrompt("Sign in with Google OAuth to use Watch Later.");
		else
		{
			char err[128] = {0};
			ShowAction("Saving to Watch Later...");
			bool ok = YouTubeOAuthAddToWatchLater(videoId, err, sizeof(err));
			CancelAction();
			if(ok) InfoPrompt("Watch Later", "Saved to your private Watch Later playlist!");
			else ErrorPrompt(err[0] ? err : "Could not save to Watch Later.");
		}
	}
	else if(act == 6) ShowAddToPlaylistDialog(videoId);
	else if(act == 7)
	{
		const char *proxy = (WiiSettings.ytProxyUrl[0]) ? WiiSettings.ytProxyUrl : "railway-default";
		char info[384];
		snprintf(info, sizeof(info),
			"Title: %.72s\nID: %s\nURL: https://youtu.be/%s\n\nOAuth: %s\nProxy: %.48s\nBuild: Wii Tube %s",
			title ? title : "(Unknown)", videoId, videoId,
			YouTubeOAuthIsSignedIn() ? "Signed In" : "Signed Out",
			proxy, APPVERSION);
		InfoPrompt("Video Info & Diagnostics", info);
	}
	else if(act == 8) ShowForceSslAuthDialog();
}

static bool ShowYouTubeCardGrid(const char *heading, const YTChannelInfo *chHeader,
                                YTVideoCard *cards, int count,
                                char *outVid, size_t outVidCap,
                                char *outTitle, size_t outTitleCap,
                                int activeTab = 0, int *outTab = NULL)
{
	if(!heading) heading = "Videos";
	outVid[0] = 0;
	outTitle[0] = 0;

	const int perPage = 6;
	int page = 0;
	int totalPages = (count > 0) ? ((count + perPage - 1) / perPage) : 1;
	bool picked = false;

	GuiImageData *cardThumbData[6] = {NULL};
	GuiImage *cardThumbImg[6] = {NULL};
	char fetchedUrl[6][256] = {{0}};
	GuiImageData *chAvData = NULL;
	if(outTab) *outTab = activeTab;
	if(chHeader && chHeader->avatarUrl[0])
	{
		char *abuf = (char *)mem2_malloc(196608, MEM2_OTHER);
		if(abuf)
		{
			u32 an = http_get_fast(chHeader->avatarUrl, abuf, 196608);
			if(an > 128)
			{
				GuiImageData *ad = new GuiImageData((u8 *)abuf, (int)an, GX_TF_RGBA8);
				if(ad && ad->GetImage()) chAvData = ad;
				else if(ad) delete ad;
			}
			mem2_free(abuf, MEM2_OTHER);
		}
	}

	while(!guiShutdown)
	{
		/* Pre-fetch thumbnails BEFORE attaching GUI elements (prevents render-loop crashes). */
		int startIdx = page * perPage;
		int onPage = count - startIdx;
		if(onPage > perPage) onPage = perPage;
		if(onPage < 0) onPage = 0;

		for(int k = 0; k < onPage; k++)
		{
			int ci = startIdx + k;
			if(cards[ci].thumbUrl[0] && strcmp(fetchedUrl[k], cards[ci].thumbUrl) != 0)
			{
				strncpy(fetchedUrl[k], cards[ci].thumbUrl, sizeof(fetchedUrl[k]) - 1);
				fetchedUrl[k][sizeof(fetchedUrl[k]) - 1] = 0;
				if(cardThumbImg[k]) { delete cardThumbImg[k]; cardThumbImg[k] = NULL; }
				if(cardThumbData[k]) { delete cardThumbData[k]; cardThumbData[k] = NULL; }
				char *tbuf = (char *)mem2_malloc(196608, MEM2_OTHER);
				if(tbuf)
				{
					u32 tn = http_get_fast(cards[ci].thumbUrl, tbuf, 196608);
					if(tn > 128)
					{
						GuiImageData *td = new GuiImageData((u8 *)tbuf, (int)tn, GX_TF_RGBA8);
						if(td && td->GetImage())
						{
							cardThumbData[k] = td;
							cardThumbImg[k] = new GuiImage(td);
						}
						else if(td) delete td;
					}
					mem2_free(tbuf, MEM2_OTHER);
				}
			}
		}

		/* Keep top bar & left icon rail 100% visible when browsing feeds!
		 * Only full-screen cover the mainWindow for Channel Profile. */
		int paneX = chHeader ? 0 : 64;
		int paneY = chHeader ? 0 : 89;
		int paneW = screenwidth - paneX;
		int paneH = screenheight - paneY;

		GuiWindow gridWin(paneW, paneH);
		gridWin.SetAlignment(ALIGN_LEFT, ALIGN_TOP);
		gridWin.SetPosition(paneX, paneY);

		GuiImage bgFill(4, 4, (GXColor){15, 15, 15, 255});
		bgFill.SetScaleX((float)paneW / 4.0f);
		bgFill.SetScaleY((float)paneH / 4.0f);
		gridWin.Append(&bgFill);

		int titleY = chHeader ? 12 : 8;
		int gridStartY = chHeader ? 104 : 38;
		int cardH = chHeader ? 156 : 148;
		int rowGap = 10;

		static const char *kChTabNames[6] = {"Home", "Videos", "Shorts", "Live", "Playlists", "Posts"};
		GuiButton *tabBtn[6] = {NULL};
		GuiText *tabTxt[6] = {NULL};
		GuiImage *tabBg[6] = {NULL};
		GuiImage *tabBgO[6] = {NULL};
		GuiImage *tabUl = NULL;
		GuiButton *bioBtn = NULL;
		GuiImage *bioBtnO = NULL;
		GuiButton *subBtn = NULL;
		GuiImage *subBg = NULL;
		GuiImage *subBgO = NULL;
		GuiText *subTxt = NULL;
		GuiImage *hdrBar = NULL;
		GuiImage *hdrLine = NULL;
		GuiImage *profAvImg = NULL;
		GuiImage *avFallback = NULL;
		GuiText *chNamePtr = NULL;
		GuiText *chStatsPtr = NULL;
		GuiText *chBioPtr = NULL;
		GuiText *titleTxtPtr = NULL;
		GuiText *pageLblPtr = NULL;
		char pgTxt[32] = {0};
		char subLine[160] = {0};
		char bioBuf[120] = {0};

		if(chHeader)
		{
			/* Top dark header bar matching channel layout (avatar + info left, 6 tabs right) */
			hdrBar = new GuiImage(4, 4, (GXColor){14, 18, 26, 255});
			hdrBar->SetAlignment(ALIGN_LEFT, ALIGN_TOP);
			hdrBar->SetPosition(0, 0);
			hdrBar->SetScaleX((float)paneW / 4.0f);
			hdrBar->SetScaleY(90.0f / 4.0f);
			gridWin.Append(hdrBar);

			GuiImageData *avUse = chAvData;
			if(!avUse && accountAvatarData && accountAvatarData->GetImage())
			{
				const YTChannelInfo *me = YouTubeOAuthGetChannel();
				if(me && me->title[0] && strcmp(me->title, chHeader->title) == 0)
					avUse = accountAvatarData;
			}
			if(avUse && avUse->GetImage())
			{
				profAvImg = new GuiImage(avUse);
				profAvImg->SetAlignment(ALIGN_LEFT, ALIGN_TOP);
				profAvImg->SetPosition(18, 12);
				profAvImg->SetScale(48, 48);
				gridWin.Append(profAvImg);
			}
			else
			{
				avFallback = new GuiImage(4, 4, (GXColor){64, 64, 64, 255});
				avFallback->SetAlignment(ALIGN_LEFT, ALIGN_TOP);
				avFallback->SetPosition(18, 12);
				avFallback->SetScaleX(48.0f / 4.0f);
				avFallback->SetScaleY(48.0f / 4.0f);
				gridWin.Append(avFallback);
			}

			int leftInfoW = 195;
			chNamePtr = new GuiText(chHeader->title, 18, (GXColor){255, 255, 255, 255});
			chNamePtr->SetAlignment(ALIGN_LEFT, ALIGN_TOP);
			chNamePtr->SetPosition(74, 16);
			chNamePtr->SetMaxWidth(leftInfoW - 20);
			chNamePtr->SetScroll(SCROLL_HORIZONTAL);
			gridWin.Append(chNamePtr);

			const char *handle = chHeader->customUrl[0] ? chHeader->customUrl : chHeader->title;
			const char *subs = chHeader->subscriberCount[0] ? chHeader->subscriberCount : "";
			const char *vids = chHeader->videoCount[0] ? chHeader->videoCount : "";
			if(subs[0] && vids[0])
				snprintf(subLine, sizeof(subLine), "%s  |  %s  |  %s", handle, subs, vids);
			else if(subs[0])
				snprintf(subLine, sizeof(subLine), "%s  |  %s", handle, subs);
			else if(vids[0])
				snprintf(subLine, sizeof(subLine), "%s  |  %s", handle, vids);
			else
				snprintf(subLine, sizeof(subLine), "%s", handle);

			chStatsPtr = new GuiText(subLine, 10, (GXColor){190, 195, 205, 255});
			chStatsPtr->SetAlignment(ALIGN_LEFT, ALIGN_TOP);
			chStatsPtr->SetPosition(74, 39);
			chStatsPtr->SetMaxWidth(leftInfoW - 10);
			chStatsPtr->SetScroll(SCROLL_HORIZONTAL);
			gridWin.Append(chStatsPtr);

			snprintf(bioBuf, sizeof(bioBuf), "%.52s%s",
				chHeader->description[0] ? chHeader->description : "Channel",
				(strlen(chHeader->description) > 52) ? " ...more" : "");
			chBioPtr = new GuiText(bioBuf, 10, (GXColor){165, 175, 190, 255});
			chBioPtr->SetAlignment(ALIGN_LEFT, ALIGN_TOP);
			chBioPtr->SetPosition(18, 66);
			chBioPtr->SetMaxWidth(240);
			gridWin.Append(chBioPtr);

			bioBtn = new GuiButton(240, 24);
			bioBtn->SetAlignment(ALIGN_LEFT, ALIGN_TOP);
			bioBtn->SetPosition(16, 62);
			bioBtnO = new GuiImage(4, 4, (GXColor){55, 70, 95, 110});
			bioBtnO->SetScaleX(240.0f / 4.0f);
			bioBtnO->SetScaleY(24.0f / 4.0f);
			bioBtn->SetImageOver(bioBtnO);
			bioBtn->SetTrigger(trigA);
			gridWin.Append(bioBtn);
			if(chHeader->channelId[0])
			{
				subBg = new GuiImage(4, 4, wt_accent_color());
				subBg->SetScaleX(88.0f / 4.0f); subBg->SetScaleY(22.0f / 4.0f);
				subBgO = new GuiImage(4, 4, (GXColor){232, 62, 62, 255});
				subBgO->SetScaleX(88.0f / 4.0f); subBgO->SetScaleY(22.0f / 4.0f);
				subTxt = new GuiText("Subscribe", 11, (GXColor){255, 255, 255, 255});
				subBtn = new GuiButton(88, 22);
				subBtn->SetAlignment(ALIGN_LEFT, ALIGN_TOP);
				subBtn->SetPosition(264, 62);
				subBtn->SetImage(subBg); subBtn->SetImageOver(subBgO);
				subBtn->SetLabel(subTxt); subBtn->SetTrigger(trigA);
				gridWin.Append(subBtn);
			}

			/* Horizontal 6-tab bar on right half: Home | Videos | Shorts | Live | Playlists | Posts */
			int tabsX = 258;
			int tabsW = paneW - tabsX - 10;
			int tabW = tabsW / 6;
			for(int t = 0; t < 6; t++)
			{
				GXColor tc = (t == activeTab) ? (GXColor){255, 255, 255, 255} : (GXColor){175, 180, 190, 255};
				tabBg[t] = new GuiImage(4, 4, (GXColor){14, 18, 26, 255});
				tabBg[t]->SetScaleX((float)tabW / 4.0f);
				tabBg[t]->SetScaleY(36.0f / 4.0f);
				tabBgO[t] = new GuiImage(4, 4, (GXColor){38, 46, 62, 255});
				tabBgO[t]->SetScaleX((float)tabW / 4.0f);
				tabBgO[t]->SetScaleY(36.0f / 4.0f);
				tabTxt[t] = new GuiText(kChTabNames[t], 12, tc);
				tabBtn[t] = new GuiButton(tabW, 36);
				tabBtn[t]->SetAlignment(ALIGN_LEFT, ALIGN_TOP);
				tabBtn[t]->SetPosition(tabsX + t * tabW, 20);
				tabBtn[t]->SetImage(tabBg[t]);
				tabBtn[t]->SetImageOver(tabBgO[t]);
				tabBtn[t]->SetLabel(tabTxt[t]);
				tabBtn[t]->SetTrigger(trigA);
				gridWin.Append(tabBtn[t]);
			}
			tabUl = new GuiImage(4, 4, (GXColor){255, 255, 255, 255});
			tabUl->SetAlignment(ALIGN_LEFT, ALIGN_TOP);
			tabUl->SetPosition(tabsX + activeTab * tabW + 8, 56);
			tabUl->SetScaleX((float)(tabW - 16) / 4.0f);
			tabUl->SetScaleY(3.0f / 4.0f);
			gridWin.Append(tabUl);

			hdrLine = new GuiImage(4, 4, (GXColor){64, 68, 78, 255});
			hdrLine->SetScaleX((float)paneW / 4.0f);
			hdrLine->SetScaleY(1.0f / 4.0f);
			hdrLine->SetAlignment(ALIGN_LEFT, ALIGN_TOP);
			hdrLine->SetPosition(0, 90);
			gridWin.Append(hdrLine);
		}
		else
		{
			titleTxtPtr = new GuiText(heading, 20, (GXColor){255, 255, 255, 255});
			titleTxtPtr->SetAlignment(ALIGN_LEFT, ALIGN_TOP);
			titleTxtPtr->SetPosition(12, titleY);
			gridWin.Append(titleTxtPtr);

			snprintf(pgTxt, sizeof(pgTxt), "Page %d / %d", page + 1, totalPages);
			pageLblPtr = new GuiText(pgTxt, 13, (GXColor){175, 175, 175, 255});
			pageLblPtr->SetAlignment(ALIGN_RIGHT, ALIGN_TOP);
			pageLblPtr->SetPosition(-16, titleY + 4);
			gridWin.Append(pageLblPtr);
		}

		int marginX = chHeader ? 24 : 10;
		int colGap = 10;
		int cardW = (paneW - marginX * 2 - colGap * 2) / 3;
		int thumbW = cardW - 6;
		int thumbH = (thumbW * 9) / 16;
		if(thumbH > cardH - 42) thumbH = cardH - 42;

		GuiButton *cardBtn[6] = {NULL};
		GuiImage *cardBg[6] = {NULL};
		GuiImage *cardBgOver[6] = {NULL};
		GuiText *cardTitle[6] = {NULL};
		GuiButton *cardMoreBtn[6] = {NULL};
		GuiImage *cardMoreBg[6] = {NULL};
		GuiImage *cardMoreBgO[6] = {NULL};
		GuiText *cardMoreTxt[6] = {NULL};
		GuiText *cardMeta[6] = {NULL};

		const char *emptyMsg = (chHeader && activeTab == 5) ? "No public posts found." :
		                       (chHeader && activeTab == 4) ? "No playlists found." :
		                       (chHeader && activeTab == 3) ? "No live streams found." :
		                       (chHeader && activeTab == 2) ? "No Shorts found." :
		                       "No videos found.";
		GuiText emptyTxt(emptyMsg, 18, (GXColor){170, 170, 170, 255});
		if(onPage == 0)
		{
			emptyTxt.SetAlignment(ALIGN_CENTRE, ALIGN_MIDDLE);
			gridWin.Append(&emptyTxt);
		}

		for(int k = 0; k < onPage; k++)
		{
			int ci = startIdx + k;
			int col = k % 3;
			int row = k / 3;
			int cx = marginX + col * (cardW + colGap);
			int cy = gridStartY + row * (cardH + rowGap);

			cardBg[k] = new GuiImage(4, 4, (GXColor){28, 28, 28, 255});
			cardBg[k]->SetScaleX((float)cardW / 4.0f);
			cardBg[k]->SetScaleY((float)cardH / 4.0f);
			cardBgOver[k] = new GuiImage(4, 4, (GXColor){78, 78, 78, 255});
			cardBgOver[k]->SetScaleX((float)cardW / 4.0f);
			cardBgOver[k]->SetScaleY((float)cardH / 4.0f);

			cardBtn[k] = new GuiButton(cardW, cardH);
			cardBtn[k]->SetAlignment(ALIGN_LEFT, ALIGN_TOP);
			cardBtn[k]->SetPosition(cx, cy);
			cardBtn[k]->SetImage(cardBg[k]);
			cardBtn[k]->SetImageOver(cardBgOver[k]);
			cardBtn[k]->SetTrigger(trigA);
			gridWin.Append(cardBtn[k]);

			if(cardThumbImg[k])
			{
				cardThumbImg[k]->SetAlignment(ALIGN_LEFT, ALIGN_TOP);
				cardThumbImg[k]->SetPosition(cx + 3, cy + 3);
				cardThumbImg[k]->SetScale(thumbW, thumbH);
				gridWin.Append(cardThumbImg[k]);
			}

			cardTitle[k] = new GuiText(cards[ci].title, 12, (GXColor){245, 245, 245, 255});
			cardTitle[k]->SetAlignment(ALIGN_LEFT, ALIGN_TOP);
			cardTitle[k]->SetPosition(cx + 4, cy + thumbH + 6);
			cardTitle[k]->SetMaxWidth(cardW - 14);
			cardTitle[k]->SetScroll(SCROLL_HORIZONTAL);
			gridWin.Append(cardTitle[k]);
			if(!cards[ci].isChannel && strlen(cards[ci].videoId) == 11)
			{
				cardMoreBg[k] = new GuiImage(4, 4, (GXColor){18, 18, 22, 215});
				cardMoreBg[k]->SetScaleX(24.0f / 4.0f);
				cardMoreBg[k]->SetScaleY(18.0f / 4.0f);
				cardMoreBgO[k] = new GuiImage(4, 4, (GXColor){90, 90, 100, 240});
				cardMoreBgO[k]->SetScaleX(24.0f / 4.0f);
				cardMoreBgO[k]->SetScaleY(18.0f / 4.0f);
				cardMoreTxt[k] = new GuiText("...", 12, (GXColor){255, 255, 255, 255});
				cardMoreBtn[k] = new GuiButton(24, 18);
				cardMoreBtn[k]->SetAlignment(ALIGN_LEFT, ALIGN_TOP);
				cardMoreBtn[k]->SetPosition(cx + thumbW - 23, cy + 5);
				cardMoreBtn[k]->SetImage(cardMoreBg[k]);
				cardMoreBtn[k]->SetImageOver(cardMoreBgO[k]);
				cardMoreBtn[k]->SetLabel(cardMoreTxt[k]);
				cardMoreBtn[k]->SetTrigger(trigA);
				gridWin.Append(cardMoreBtn[k]);
			}

			cardMeta[k] = new GuiText(cards[ci].meta, 11, (GXColor){175, 175, 175, 255});
			cardMeta[k]->SetAlignment(ALIGN_LEFT, ALIGN_TOP);
			cardMeta[k]->SetPosition(cx + 4, cy + thumbH + 24);
			cardMeta[k]->SetMaxWidth(cardW - 8);
			gridWin.Append(cardMeta[k]);
		}

		/* Bottom controls inside pane */
		GuiImage prevBg(4, 4, (GXColor){45, 45, 45, 255});
		prevBg.SetScaleX(104.0f / 4.0f);
		prevBg.SetScaleY(30.0f / 4.0f);
		GuiImage prevBgO(4, 4, (GXColor){90, 90, 90, 255});
		prevBgO.SetScaleX(104.0f / 4.0f);
		prevBgO.SetScaleY(30.0f / 4.0f);
		GuiText prevTxt("Prev", 14, (GXColor){240, 240, 240, 255});
		GuiButton prevBtn(104, 30);
		prevBtn.SetAlignment(ALIGN_LEFT, ALIGN_BOTTOM);
		prevBtn.SetPosition(marginX, -8);
		prevBtn.SetImage(&prevBg);
		prevBtn.SetImageOver(&prevBgO);
		prevBtn.SetLabel(&prevTxt);
		prevBtn.SetTrigger(trigA);
		if(page > 0) gridWin.Append(&prevBtn);

		GuiImage backBg(4, 4, (GXColor){64, 64, 64, 255});
		backBg.SetScaleX(124.0f / 4.0f);
		backBg.SetScaleY(30.0f / 4.0f);
		GuiImage backBgO(4, 4, (GXColor){105, 105, 105, 255});
		backBgO.SetScaleX(124.0f / 4.0f);
		backBgO.SetScaleY(30.0f / 4.0f);
		GuiText backTxt("Back (B)", 14, (GXColor){255, 255, 255, 255});
		GuiButton backBtn(124, 30);
		backBtn.SetAlignment(ALIGN_CENTRE, ALIGN_BOTTOM);
		backBtn.SetPosition(0, -8);
		backBtn.SetImage(&backBg);
		backBtn.SetImageOver(&backBgO);
		backBtn.SetLabel(&backTxt);
		backBtn.SetTrigger(trigA);
		backBtn.SetTrigger(trigB);
		gridWin.Append(&backBtn);

		GuiImage nextBg(4, 4, (GXColor){45, 45, 45, 255});
		nextBg.SetScaleX(104.0f / 4.0f);
		nextBg.SetScaleY(30.0f / 4.0f);
		GuiImage nextBgO(4, 4, (GXColor){90, 90, 90, 255});
		nextBgO.SetScaleX(104.0f / 4.0f);
		nextBgO.SetScaleY(30.0f / 4.0f);
		GuiText nextTxt("Next", 14, (GXColor){240, 240, 240, 255});
		GuiButton nextBtn(104, 30);
		nextBtn.SetAlignment(ALIGN_RIGHT, ALIGN_BOTTOM);
		nextBtn.SetPosition(-marginX, -8);
		nextBtn.SetImage(&nextBg);
		nextBtn.SetImageOver(&nextBgO);
		nextBtn.SetLabel(&nextTxt);
		nextBtn.SetTrigger(trigA);
		if(page + 1 < totalPages) gridWin.Append(&nextBtn);

		/* Hide & disable menuWindow while full-screen Channel Page is open so clicks never bleed to tvBtn/searchBtn! */
		SuspendGui();
		if(chHeader) SetChromeVisible(false);
		mainWindow->Append(&gridWin);
		ResumeGui();
		if(g_startupSplashWin)
			CloseStartupLogoSplash();

		int action = 0;
		while(action == 0 && !guiShutdown)
		{
			usleep(THREAD_SLEEP);
			if(backBtn.GetState() == STATE_CLICKED) action = 1;
			else if(page > 0 && prevBtn.GetState() == STATE_CLICKED) action = 2;
			else if(page + 1 < totalPages && nextBtn.GetState() == STATE_CLICKED) action = 3;
			else if(ytTvRequested || ytRailFeedQuery[0] || ytShortsRequested || ytPostsRequested || ytAccountRequested || ytSearchRequested)
			{
				action = 1; /* let top-bar / rail click take over immediately! */
			}
			else if(chHeader && subBtn && subBtn->GetState() == STATE_CLICKED)
				action = 31;
			else if(chHeader && bioBtn && bioBtn->GetState() == STATE_CLICKED)
			{
				action = 30;
			}
			else
			{
				if(chHeader && outTab)
				{
					for(int t = 0; t < 6; t++)
					{
						if(tabBtn[t] && tabBtn[t]->GetState() == STATE_CLICKED)
						{
							action = 20 + t;
							break;
						}
					}
				}
				if(action == 0)
				{
					for(int k = 0; k < onPage; k++)
					{
						if(cardMoreBtn[k] && cardMoreBtn[k]->GetState() == STATE_CLICKED)
						{
							action = 40 + k;
							break;
						}
						if(cardBtn[k] && cardBtn[k]->GetState() == STATE_CLICKED)
						{
							action = 10 + k;
							break;
						}
					}
				}
			}
		}

		SuspendGui();
		mainWindow->Remove(&gridWin);
		if(chHeader) SetChromeVisible(true);
		ResumeGui();

		for(int k = 0; k < onPage; k++)
		{
			if(cardTitle[k]) delete cardTitle[k];
			if(cardMoreBtn[k]) delete cardMoreBtn[k];
			if(cardMoreBg[k]) delete cardMoreBg[k];
			if(cardMoreBgO[k]) delete cardMoreBgO[k];
			if(cardMoreTxt[k]) delete cardMoreTxt[k];
			if(cardMeta[k]) delete cardMeta[k];
			if(cardBtn[k]) delete cardBtn[k];
			if(cardBg[k]) delete cardBg[k];
			if(cardBgOver[k]) delete cardBgOver[k];
		}
		if(profAvImg) delete profAvImg;
		if(avFallback) delete avFallback;
		if(chNamePtr) delete chNamePtr;
		if(chStatsPtr) delete chStatsPtr;
		if(chBioPtr) delete chBioPtr;
		if(titleTxtPtr) delete titleTxtPtr;
		if(pageLblPtr) delete pageLblPtr;
		if(bioBtn) delete bioBtn;
		if(bioBtnO) delete bioBtnO;
		if(subBtn) delete subBtn;
		if(subBg) delete subBg;
		if(subBgO) delete subBgO;
		if(subTxt) delete subTxt;
		if(tabUl) delete tabUl;
		if(hdrBar) delete hdrBar;
		if(hdrLine) delete hdrLine;
		for(int t = 0; t < 6; t++)
		{
			if(tabBtn[t]) delete tabBtn[t];
			if(tabTxt[t]) delete tabTxt[t];
			if(tabBg[t]) delete tabBg[t];
			if(tabBgO[t]) delete tabBgO[t];
		}

		if(action == 1) break;
		if(action == 2) { page--; continue; }
		if(action == 3) { page++; continue; }
		if(action == 31)
		{
			if(!YouTubeOAuthIsSignedIn())
				ErrorPrompt("Sign in to subscribe to channels.");
			else
			{
				char serr[128] = {0};
				ShowAction("Subscribing...");
				bool ok = YouTubeOAuthSubscribe(chHeader->channelId, serr, sizeof(serr));
				CancelAction();
				if(ok) InfoPrompt("Subscribed!", "Channel added to your YouTube subscriptions.");
				else ErrorPrompt(serr[0] ? serr : "Could not subscribe.");
			}
			continue;
		}
		if(action == 30)
		{
			ShowChannelBioDialog(chHeader->title, chHeader->description);
			continue;
		}
		if(action >= 40 && action < 46)
		{
			int ci = startIdx + (action - 40);
			if(ci >= 0 && ci < count && strlen(cards[ci].videoId) == 11)
				ShowVideoCardOptionsDialog(cards[ci].videoId, cards[ci].title);
			continue;
		}
		if(action >= 20 && action < 26)
		{
			if(outTab) *outTab = action - 20;
			break;
		}
		if(action >= 10)
		{
			int ci = startIdx + (action - 10);
			if(strcmp(cards[ci].videoId, "post") == 0)
			{
				ShowPostViewerDialog(&cards[ci]);
				continue;
			}
			if(strcmp(cards[ci].videoId, "wl_private") == 0 || strncmp(cards[ci].videoId, "PL", 2) == 0)
			{
				if(YouTubeOAuthIsSignedIn())
				{
					ShowAction("Loading playlist...");
					YTVideoCard pcards[18];
					int pcnt = YouTubeOAuthGetPlaylistVideos(cards[ci].videoId, pcards, 18);
					CancelAction();
					if(pcnt > 0)
					{
						char pvid[32] = {0}, ptitle[128] = {0};
						if(ShowYouTubeCardGrid(cards[ci].title, NULL, pcards, pcnt, pvid, sizeof(pvid), ptitle, sizeof(ptitle)) && pvid[0])
						{
							snprintf(outVid, outVidCap, "%s", pvid);
							snprintf(outTitle, outTitleCap, "%s", ptitle);
							picked = true;
							break;
						}
						continue;
					}
					InfoPrompt(cards[ci].title, "Playlist is empty (or sign out & in again for Watch Later access).");
					continue;
				}
				InfoPrompt("Playlist", cards[ci].title);
				continue;
			}
			if(strlen(cards[ci].videoId) != 11 && strncmp(cards[ci].videoId, "UC", 2) != 0)
			{
				InfoPrompt("Playlist", cards[ci].title);
				continue;
			}
			const YTChannelInfo *me = YouTubeOAuthGetChannel();
			if(chHeader && activeTab == 1 && YouTubeOAuthIsSignedIn() && me && me->channelId[0] &&
			   strcmp(chHeader->channelId, me->channelId) == 0 && strlen(cards[ci].videoId) == 11)
			{
				GuiWindow edDlg(screenwidth, screenheight);
				GuiImage eDim(4, 4, (GXColor){0, 0, 0, 190}); eDim.SetScaleX((float)screenwidth / 4.0f); eDim.SetScaleY((float)screenheight / 4.0f); edDlg.Append(&eDim);
				GuiImage ePan(4, 4, (GXColor){24, 24, 28, 255}); ePan.SetScaleX(360.0f / 4.0f); ePan.SetScaleY(190.0f / 4.0f); ePan.SetAlignment(ALIGN_CENTRE, ALIGN_MIDDLE); edDlg.Append(&ePan);
				GuiText eHdr("Your Video", 18, (GXColor){255, 255, 255, 255}); eHdr.SetAlignment(ALIGN_CENTRE, ALIGN_MIDDLE); eHdr.SetPosition(0, -68); edDlg.Append(&eHdr);
				GuiImage wBg(4, 4, (GXColor){48, 52, 62, 255}); wBg.SetScaleX(280.0f / 4.0f); wBg.SetScaleY(36.0f / 4.0f);
				GuiImage wBgO(4, 4, (GXColor){90, 96, 112, 255}); wBgO.SetScaleX(280.0f / 4.0f); wBgO.SetScaleY(36.0f / 4.0f);
				GuiImage tBg(4, 4, (GXColor){48, 52, 62, 255}); tBg.SetScaleX(280.0f / 4.0f); tBg.SetScaleY(36.0f / 4.0f);
				GuiImage tBgO(4, 4, (GXColor){90, 96, 112, 255}); tBgO.SetScaleX(280.0f / 4.0f); tBgO.SetScaleY(36.0f / 4.0f);
				GuiText wTxt("Watch Video", 15, (GXColor){255, 255, 255, 255}); GuiButton wBtn(280, 36); wBtn.SetAlignment(ALIGN_CENTRE, ALIGN_MIDDLE); wBtn.SetPosition(0, -22); wBtn.SetImage(&wBg); wBtn.SetImageOver(&wBgO); wBtn.SetLabel(&wTxt); wBtn.SetTrigger(trigA); edDlg.Append(&wBtn);
				GuiText tTxt("Edit Title", 15, (GXColor){255, 255, 255, 255}); GuiButton tBtn(280, 36); tBtn.SetAlignment(ALIGN_CENTRE, ALIGN_MIDDLE); tBtn.SetPosition(0, 24); tBtn.SetImage(&tBg); tBtn.SetImageOver(&tBgO); tBtn.SetLabel(&tTxt); tBtn.SetTrigger(trigA); edDlg.Append(&tBtn);
				GuiText cTxt("Cancel (B)", 14, (GXColor){210, 214, 224, 255}); GuiButton cBtn(150, 28); cBtn.SetAlignment(ALIGN_CENTRE, ALIGN_MIDDLE); cBtn.SetPosition(0, 70); cBtn.SetLabel(&cTxt); cBtn.SetTrigger(trigA); cBtn.SetTrigger(trigB); edDlg.Append(&cBtn);
				SuspendGui(); mainWindow->Append(&edDlg); ResumeGui();
				int ea = 0; while(ea == 0 && !guiShutdown) { usleep(THREAD_SLEEP); if(wBtn.GetState() == STATE_CLICKED) ea = 1; else if(tBtn.GetState() == STATE_CLICKED) ea = 2; else if(cBtn.GetState() == STATE_CLICKED) ea = 3; }
				SuspendGui(); mainWindow->Remove(&edDlg); ResumeGui();
				if(ea == 3) continue;
				if(ea == 2)
				{
					char nt[104] = {0}; snprintf(nt, sizeof(nt), "%s", cards[ci].title);
					if(OnScreenKeyboard(nt, 100) && nt[0])
					{
						char err[128] = {0}; ShowAction("Updating title...");
						bool ok = YouTubeOAuthUpdateVideoTitle(cards[ci].videoId, nt, err, sizeof(err)); CancelAction();
						if(ok) { snprintf(cards[ci].title, sizeof(cards[ci].title), "%s", nt); InfoPrompt("Updated", "Video title updated on YouTube!"); }
						else ErrorPrompt(err[0] ? err : "Could not update title.");
					}
					continue;
				}
			}
			YouTubeSetNextIsLive(cards[ci].isLive);
			snprintf(outVid, outVidCap, "%s", cards[ci].videoId);
			snprintf(outTitle, outTitleCap, "%s", cards[ci].title);
			picked = true;
			break;
		}
	}

	for(int k = 0; k < 6; k++)
	{
		if(cardThumbImg[k]) delete cardThumbImg[k];
		if(cardThumbData[k]) delete cardThumbData[k];
	}
	if(chAvData) delete chAvData;
	return picked;
}

static bool ShowYouTubeChannelPage(const char *channelId, const YTChannelInfo *initInfo,
                                   char *outVid, size_t outVidCap,
                                   char *outTitle, size_t outTitleCap)
{
	YTChannelInfo info;
	if(initInfo) info = *initInfo;
	else memset(&info, 0, sizeof(info));
	if(channelId && channelId[0] && strncmp(channelId, "UC", 2) == 0 && !info.customUrl[0])
	{
		ShowAction("Loading channel...");
		YTChannelInfo fetched;
		if(YouTubeFetchPublicChannelInfo(channelId, info.title, &fetched))
			info = fetched;
		CancelAction();
	}
	int tab = 0;
	while(!guiShutdown)
	{
		YTVideoCard cards[18];
		ShowAction("Loading...");
		int cnt = YouTubeGetChannelTabCards(&info, channelId, tab, cards, 18);
		CancelAction();
		int nextTab = tab;
		bool picked = ShowYouTubeCardGrid(info.title, &info, cards, cnt, outVid, outVidCap, outTitle, outTitleCap, tab, &nextTab);
		if(picked && outVid[0])
			return true;
		if(nextTab != tab)
		{
			tab = nextTab;
			continue;
		}
		break;
	}
	return false;
}

/* Properly sized multi-line Device Connect dialog (fixes text overflow bug).
 * Returns true if a phone sent a video to play (fills outVid/outTitle). */
static bool ShowDeviceConnectDialog(const char *code, const char *remoteUrl,
                                    char *outVid, size_t outVidCap,
                                    char *outTitle, size_t outTitleCap)
{
	outVid[0] = 0;
	outTitle[0] = 0;

	GuiWindow dlg(screenwidth, screenheight);
	GuiImage dim(4, 4, (GXColor){0, 0, 0, 195});
	dim.SetScaleX((float)screenwidth / 4.0f);
	dim.SetScaleY((float)screenheight / 4.0f);
	dlg.Append(&dim);

	GuiImage panel(4, 4, (GXColor){26, 26, 26, 255});
	panel.SetScaleX(492.0f / 4.0f);
	panel.SetScaleY(260.0f / 4.0f);
	panel.SetAlignment(ALIGN_CENTRE, ALIGN_MIDDLE);
	dlg.Append(&panel);

	GuiImage borderTop(4, 4, (GXColor){110, 110, 110, 255});
	borderTop.SetScaleX(492.0f / 4.0f);
	borderTop.SetScaleY(2.0f / 4.0f);
	borderTop.SetAlignment(ALIGN_CENTRE, ALIGN_MIDDLE);
	borderTop.SetPosition(0, -129);
	dlg.Append(&borderTop);

	GuiText hdr("Device Connect", 24, (GXColor){255, 255, 255, 255});
	hdr.SetAlignment(ALIGN_CENTRE, ALIGN_MIDDLE);
	hdr.SetPosition(0, -90);
	dlg.Append(&hdr);

	char codeLine[48];
	snprintf(codeLine, sizeof(codeLine), "TV Code: %s", code);
	GuiText codeTxt(codeLine, 34, (GXColor){255, 255, 255, 255});
	codeTxt.SetAlignment(ALIGN_CENTRE, ALIGN_MIDDLE);
	codeTxt.SetPosition(0, -42);
	dlg.Append(&codeTxt);

	GuiText hintTxt("Open on your phone browser:", 14, (GXColor){185, 185, 185, 255});
	hintTxt.SetAlignment(ALIGN_CENTRE, ALIGN_MIDDLE);
	hintTxt.SetPosition(0, 6);
	dlg.Append(&hintTxt);

	const char *dispUrl = (remoteUrl && remoteUrl[0]) ? remoteUrl : "wiitube.org/remote";
	if(strncmp(dispUrl, "https://", 8) == 0) dispUrl += 8;
	GuiText urlTxt(dispUrl, 15, (GXColor){225, 225, 225, 255});
	urlTxt.SetAlignment(ALIGN_CENTRE, ALIGN_MIDDLE);
	urlTxt.SetPosition(0, 30);
	urlTxt.SetMaxWidth(452);
	dlg.Append(&urlTxt);

	GuiText waitTxt("Waiting for video from your phone...", 13, (GXColor){255, 210, 115, 255});
	waitTxt.SetAlignment(ALIGN_CENTRE, ALIGN_MIDDLE);
	waitTxt.SetPosition(0, 60);
	dlg.Append(&waitTxt);

	GuiImage cBg(4, 4, (GXColor){64, 64, 64, 255});
	cBg.SetScaleX(150.0f / 4.0f);
	cBg.SetScaleY(34.0f / 4.0f);
	GuiImage cBgO(4, 4, (GXColor){105, 105, 105, 255});
	cBgO.SetScaleX(150.0f / 4.0f);
	cBgO.SetScaleY(34.0f / 4.0f);
	GuiText cTxt("Cancel (B)", 15, (GXColor){255, 255, 255, 255});
	GuiButton cancelBtn(150, 34);
	cancelBtn.SetAlignment(ALIGN_CENTRE, ALIGN_MIDDLE);
	cancelBtn.SetPosition(0, 98);
	cancelBtn.SetImage(&cBg);
	cancelBtn.SetImageOver(&cBgO);
	cancelBtn.SetLabel(&cTxt);
	cancelBtn.SetTrigger(trigA);
	cancelBtn.SetTrigger(trigB);
	dlg.Append(&cancelBtn);

	SuspendGui();
	mainWindow->Append(&dlg);
	ResumeGui();

	bool gotVideo = false;
	for(int tick = 0; tick < 600 && !guiShutdown; tick++)
	{
		if(cancelBtn.GetState() == STATE_CLICKED)
			break;
		if(tick % 10 == 0)
		{
			int pr = YouTubeRemotePoll(code, outVid, outVidCap, outTitle, outTitleCap);
			if(pr == 1 && outVid[0])
			{
				gotVideo = true;
				break;
			}
			if(pr < 0)
				break;
		}
		usleep(200000);
	}

	SuspendGui();
	mainWindow->Remove(&dlg);
	ResumeGui();
	return gotVideo;
}

static void MenuBrowse(int menu)
{
	ShutoffRumble();
	ResetFiles();

	switch(menu)
	{
		case MENU_BROWSE_VIDEOS:
			strcpy(browser.dir, WiiSettings.videosFolder);
			break;
		case MENU_BROWSE_MUSIC:
			strcpy(browser.dir, WiiSettings.musicFolder);
			break;
		case MENU_BROWSE_ONLINEMEDIA:
			strcpy(browser.dir, WiiSettings.onlinemediaFolder);
			break;
		default:
			return;
	}

	browser.menu = menu;

	GuiTrigger trigPlus;
	trigPlus.SetButtonOnlyTrigger(-1, WPAD_BUTTON_PLUS | WPAD_CLASSIC_BUTTON_PLUS, PAD_BUTTON_Y, CTR_BUTTON_Y);

	GuiTrigger trigMinus;
	trigMinus.SetButtonOnlyTrigger(-1, WPAD_BUTTON_MINUS | WPAD_CLASSIC_BUTTON_MINUS, PAD_BUTTON_X, CTR_BUTTON_X);

	GuiButton upOneLevelBtn(0,0);
	upOneLevelBtn.SetTrigger(trigB);
	upOneLevelBtn.SetSelectable(false);

	if(isDynamic) {
		sprintf(curTheme, "%s", "dynamic");
		ChangeTheme();
	}
	
	GuiText backBtnTxt("Resume", 18, (GXColor){255, 255, 255, 255});
	backBtnTxt.SetAlignment(ALIGN_RIGHT, ALIGN_TOP);
	backBtnTxt.SetPosition(-74, 10);
	GuiImage backBtnImg(btnBottom);
	GuiImage backBtnImgOver(btnBottomOver);
	if(screenwidth > 640) {
		backBtnImg.SetScaleX(1.112f);
		backBtnImgOver.SetScaleX(1.112f);
	}
	GuiImage backBtnArrow(arrowRightSmall);
	backBtnArrow.SetAlignment(ALIGN_RIGHT, ALIGN_TOP);
	backBtnArrow.SetPosition(-54, 11);
	GuiButton backBtn(screenwidth, btnBottom->GetHeight());
	backBtn.SetAlignment(ALIGN_LEFT, ALIGN_BOTTOM);
	backBtn.SetPosition(0, 0);
	backBtn.SetLabel(&backBtnTxt);
	backBtn.SetImage(&backBtnImg);
	backBtn.SetImageOver(&backBtnImgOver);
	backBtn.SetIcon(&backBtnArrow);
	backBtn.SetTrigger(trigA);

	int play = -1;
	int pagesize = 11;
	char origname[1024]; // store original filename when performing searches

	if(VideoImgVisible() && menu != MENU_BROWSE_MUSIC)
		pagesize = 10;
	else if(menu == MENU_BROWSE_MUSIC || (menu == MENU_BROWSE_ONLINEMEDIA && wiiAudioOnly()))
		pagesize = 8;

	if(menu == MENU_BROWSE_ONLINEMEDIA || (WiiSettings.artwork && (menu == MENU_BROWSE_VIDEOS || menu == MENU_BROWSE_MUSIC)))
	{
		fileBrowser = new GuiFileBrowser(screenwidth-268, pagesize);
		fileBrowser->SetRightCutoff();
		LWP_CreateThread (&thumbthread, ThumbThread, NULL, NULL, 0, 60);
	}
	else
	{
		fileBrowser = new GuiFileBrowser(screenwidth-68, pagesize);
	}

	fileBrowser->SetAlignment(ALIGN_LEFT, ALIGN_TOP);
	fileBrowser->SetPosition(68, 90);

	GuiButton playlistAddBtn(0, 0);
	playlistAddBtn.SetTrigger(&trigPlus);
	playlistAddBtn.SetSelectable(false);

	GuiButton playlistResetBtn(0, 0);
	playlistResetBtn.SetTrigger(&trigMinus);
	playlistResetBtn.SetSelectable(false);

	BROWSERENTRY *currentIndex = NULL;
	bool ytActive = false;

	if(menu == MENU_BROWSE_ONLINEMEDIA)
	{
		if(!browserOnlineMedia.first)
		{
			// check if file exists
			struct stat buf;
			char filepath[1024];
			sprintf(filepath, "%s/onlinemedia.xml", appPath);

			if(stat(filepath, &buf) == 0)
				ErrorPrompt("Online media file is invalid.");
			//else
			//	ErrorPrompt("Online media file not found.");

			(void)onlinePLS;
			YouTubeShowHome();
			ytActive = true;
			hide_onlinemediafolder = true;
			extern bool g_ytReloadRecommended;
			if(g_ytReloadRecommended)
			{
				g_ytReloadRecommended = false;
				StartStartupLogoSplash();
				strcpy(ytRailFeedQuery, "popular trending videos 2026");
				strcpy(ytRailFeedTitle, "Recommended");
			}
			
		//	if(menuPrevious == MENU_BROWSE_ONLINEMEDIA)
		//		menuPrevious = MENU_BROWSE_VIDEOS;
		//	UndoChangeMenu();
		//	goto done;
		}

		thumbImg = new GuiImage;
		thumbImg->SetAlignment(ALIGN_RIGHT, ALIGN_TOP);
		thumbImg->SetVisible(false);
		thumbImg->SetPosition(-34, 91);
		mainWindow->Append(thumbImg);
		
		// PLX desc/year
		fileYear = new GuiText(NULL, 16, (GXColor){200, 200, 200, 255});
		fileYear->SetAlignment(ALIGN_RIGHT, ALIGN_BOTTOM);
		fileYear->SetPosition(-26, -107);
		
		fileInfo = new GuiText(NULL, 14, (GXColor){255, 255, 255, 255});
		fileInfo->SetAlignment(ALIGN_LEFT, ALIGN_BOTTOM);
		fileInfo->SetPosition(CONF_GetAspectRatio() == CONF_ASPECT_16_9 ? 608 : 396, -92);
		fileInfo->SetWrap(true, 230);
		mainWindow->Append(fileInfo);
		mainWindow->Append(fileYear);
	} else if ((menu == MENU_BROWSE_VIDEOS || menu == MENU_BROWSE_MUSIC) && WiiSettings.artwork) {
		thumbImg = new GuiImage;
		thumbImg->SetAlignment(ALIGN_RIGHT, ALIGN_TOP);
		thumbImg->SetVisible(false);
		thumbImg->SetPosition(-34, 91);
		mainWindow->Append(thumbImg);
		
		fileYear = new GuiText(NULL, 16, (GXColor){200, 200, 200, 255});
		fileYear->SetAlignment(ALIGN_RIGHT, ALIGN_BOTTOM);
	//	fileYear->SetVisible(false);
		fileYear->SetPosition(-26, -107);
		// description
		fileInfo = new GuiText(NULL, 14, (GXColor){255, 255, 255, 255});
		fileInfo->SetAlignment(ALIGN_LEFT, ALIGN_BOTTOM);
	//	fileInfo->SetVisible(false);
		fileInfo->SetPosition(CONF_GetAspectRatio() == CONF_ASPECT_16_9 ? 608 : 396, -92);
		fileInfo->SetWrap(true, 230);
		mainWindow->Append(fileInfo);
		mainWindow->Append(fileYear);
	}

	if(VideoImgVisible() && menu != MENU_BROWSE_MUSIC) // a video is loaded
	{
		if(!nowPlaying->IsVisible())
		{
			// This fixes the filenames with a "."
			if(!WiiSettings.hideExtensions)
				StripExt(loadedFileDisplay);
			
			nowPlaying->SetText(loadedFileDisplay);
			nowPlaying->SetVisible(true);
		}

		backBtn.SetLabel(nowPlaying, 1);
		mainWindow->Append(&backBtn);
	}
	ResumeGui();

	// populate initial directory listing

	// check if USB drive is not yet mounted - delay if not
	static bool firstLoad = true;
	if(firstLoad && strncmp(browser.dir, "usb", 3) == 0 && !ChangeInterface(browser.dir, false))
	{
		firstLoad = false; // only do this on initial application load
		
		// wait to see if USB mounts soon
		int progsleep = 400000;

		while(progsleep > 0 && !guiShutdown)
		{
			if(ChangeInterface(browser.dir, false))
				break;
			usleep(THREAD_SLEEP);
			progsleep -= THREAD_SLEEP;
		}

		// still not mounted - wait an additional 8 seconds
		if(!ChangeInterface(browser.dir, false))
		{
			mainWindow->Append(disabled);
			mainWindow->SetState(STATE_DISABLED);
			ShowAction("Loading...");
			u64 start = gettime();
			usleep(THREAD_SLEEP);

			while(diff_sec(start, gettime()) < 8 && !guiShutdown)
			{
				if(ChangeInterface(browser.dir, false))
					break;
				usleep(THREAD_SLEEP);
			}
		}
	}

	if(strncmp(browser.dir, "http:", 5) == 0 || strncmp(browser.dir, "https:", 6) == 0)
	{
		mainWindow->Append(disabled);
		mainWindow->SetState(STATE_DISABLED);
		ShowAction("Loading...");
	}

	if(!ytActive)
		BrowserChangeFolder(false);
	else
		fileBrowser->ResetState();

	if(mainWindow->Find(disabled))
	{
		CancelAction();
		mainWindow->Remove(disabled);
		mainWindow->SetState(STATE_DEFAULT);
	}

	if(findLoadedFile == 2)
	{
		findLoadedFile = 0;
		fileBrowser->TriggerUpdate();
	}

	SuspendGui();
	mainWindow->Append(fileBrowser);
	mainWindow->Append(&upOneLevelBtn);
	ResumeGui();

	if(menu == MENU_BROWSE_MUSIC || menu == MENU_BROWSE_ONLINEMEDIA)
	{
		SuspendGui();
		audiobar->SetState(STATE_DEFAULT);
		HideAudioVolumeLevelBar();

		if(menu == MENU_BROWSE_MUSIC) // add playlist functionality
		{
			audiobarPlaylistBtn->SetVisible(true);
			audiobarModeBtn->SetVisible(true);
			audiobarBackwardBtn->SetVisible(true);
			audiobarForwardBtn->SetVisible(true);
			audiobarPlaylistBtn->SetState(STATE_DEFAULT);
			audiobarModeBtn->SetState(STATE_DEFAULT);
			audiobarBackwardBtn->SetState(STATE_DEFAULT);
			audiobarForwardBtn->SetState(STATE_DEFAULT);
			mainWindow->Append(&playlistAddBtn);
			mainWindow->Append(&playlistResetBtn);
			UpdateAudiobarModeBtn();
			mainWindow->Append(audiobar);
		}
		else // hide playlist functionality for online media area
		{
			audiobarPlaylistBtn->SetVisible(false);
			audiobarModeBtn->SetVisible(false);
			audiobarBackwardBtn->SetVisible(false);
			audiobarForwardBtn->SetVisible(false);
			audiobarPlaylistBtn->SetState(STATE_DISABLED);
			audiobarModeBtn->SetState(STATE_DISABLED);
			audiobarBackwardBtn->SetState(STATE_DISABLED);
			audiobarForwardBtn->SetState(STATE_DISABLED);

			if(wiiAudioOnly())
				mainWindow->Append(audiobar);
		}
		
		if(wiiGetTimeLength() == 0)
		{
			audiobarProgressBtn->SetVisible(false);
			audiobarProgressBtn->SetState(STATE_DISABLED);
			audiobarProgressLeftImg->SetVisible(false);
			audiobarProgressMidImg->SetVisible(false);
		}
		ResumeGui();
	}

	while(menuCurrent == menu && !guiShutdown)
	{
		usleep(THREAD_SLEEP);

		if(findLoadedFile == 2)
		{
			findLoadedFile = 0;
			fileBrowser->TriggerUpdate();
		}

		// devices were inserted or removed - update the filebrowser!
		if(devicesChanged)
		{
			devicesChanged = false;

			// video is no longer loaded - remove back button
			if(pagesize == 10 && !VideoImgVisible())
			{
				pagesize = 11;
				SuspendGui();
				fileBrowser->ChangeSize(pagesize);
				mainWindow->Remove(&backBtn);
				ResumeGui();
			}

			if(!ChangeInterface(browser.dir, SILENT))
			{
				fileBrowser->SetState(STATE_DISABLED);
	
				if(!BrowserChangeFolder(false))
					goto done;
	
				fileBrowser->ResetState();
			}
		}

		// up one level
		if(upOneLevelBtn.GetState() == STATE_CLICKED)
		{
			upOneLevelBtn.ResetState();

			if(browser.selIndex && browser.selIndex->file && strncmp(browser.selIndex->file, "http:", 5) == 0)
			{
				mainWindow->Append(disabled);
				mainWindow->SetState(STATE_DISABLED);
				ShowAction("Loading...");
			}
			if(browser.dir[0] != 0)
			{
				fileBrowser->SetState(STATE_DISABLED);
				browser.selIndex = browser.first;
				if(!BrowserChangeFolder())
				{
					CancelAction();
					mainWindow->Remove(disabled);
					mainWindow->SetState(STATE_DEFAULT);
					goto done;
				}
			}
			fileBrowser->ResetState();
			CancelAction();
			mainWindow->Remove(disabled);
			mainWindow->SetState(STATE_DEFAULT);
		}

		if(ytTvRequested)
		{
			ytTvRequested = false;
			if(!InitializeNetwork(false))
			{
				ErrorPrompt("Unable to initialize network!");
			}
			else
			{
				char rcode[16] = {0}, rurl[160] = {0}, rerr[128] = {0};
				ShowAction("Connecting Device Connect...");
				bool rok = YouTubeRemoteCreate(rcode, sizeof(rcode), rurl, sizeof(rurl), rerr, sizeof(rerr));
				CancelAction();
				if(!rok)
				{
					ErrorPrompt(rerr[0] ? rerr : "Device Connect unavailable.");
				}
				else
				{
					YouTubeSetActiveRemoteCode(rcode);
					char rvid[24] = {0}, rtitle[128] = {0};
					if(ShowDeviceConnectDialog(rcode, rurl, rvid, sizeof(rvid), rtitle, sizeof(rtitle)) && rvid[0])
					{
						YouTubeRemoteReportState(rcode, "loading", rtitle, rvid);
						char rwatch[64];
						snprintf(rwatch, sizeof(rwatch), "yt://watch/%s", rvid);
						ShowAction("Loading video from phone...");
						http_set_status_cb(ShowAction);
						YTStreamInfo yt;
						bool ok = YouTubeResolveStream(rwatch, &yt);
						http_set_status_cb(NULL);
						CancelAction();
						if(ok)
						{
							snprintf(loadedFileDisplay, 128, "%s", yt.title[0] ? yt.title : (rtitle[0] ? rtitle : "YouTube Video"));
							wiiSetUserAgent(yt.userAgent);
							wiiSetAudioStream(yt.audioUrl[0] ? yt.audioUrl : NULL);
							strncpy(loadedFile, yt.videoUrl, 2047);
							loadedFile[2047] = 0;
							strcpy(loadedDevice, "internet");
							int res = LoadNewFile();
							if(res == 1) goto done;
						}
						else
						{
							YouTubeRemoteReportState(rcode, "stopped", rtitle, rvid);
							ErrorPrompt(yt.error[0] ? yt.error : "Error loading video from phone.");
						}
					}
				}
			}
			continue;
		}
		if(ytShortsRequested)
		{
			ytShortsRequested = false;
			if(!InitializeNetwork(false))
			{
				ErrorPrompt("Unable to initialize network!");
				continue;
			}
			YTVideoCard shorts[18];
			int scnt = YouTubeLoadCardsCache("shorts", shorts, 18);
			if(scnt <= 0)
			{
				ShowAction("Loading Shorts...");
				int subN = 0;
				if(YouTubeOAuthIsSignedIn())
					subN = YouTubeOAuthGetSubscriptionsFeed(shorts, 6);
				int genN = YouTubeSearchShorts(shorts + subN, 18 - subN);
				scnt = subN + genN;
				CancelAction();
				if(scnt > 0) YouTubeSaveCardsCache("shorts", shorts, scnt);
			}
			char svid[32] = {0}, stitle[128] = {0};
			if(scnt > 0 && ShowYouTubeShortsViewer(shorts, scnt, svid, sizeof(svid), stitle, sizeof(stitle)) && svid[0])
			{
				g_wtQueueCount = 0; g_wtQueueIdx = -1;
				for(int qi = 0; qi < scnt && qi < 18; qi++) {
					if(strlen(shorts[qi].videoId) == 11) {
						strncpy(g_wtQueueIds[g_wtQueueCount], shorts[qi].videoId, 15); g_wtQueueIds[g_wtQueueCount][15] = 0;
						strncpy(g_wtQueueTitles[g_wtQueueCount], shorts[qi].title, 127); g_wtQueueTitles[g_wtQueueCount][127] = 0;
						if(strcmp(shorts[qi].videoId, svid) == 0) g_wtQueueIdx = g_wtQueueCount;
						g_wtQueueCount++;
					}
				}
				char swatch[64];
				snprintf(swatch, sizeof(swatch), "yt://watch/%s", svid);
				ShowAction("Loading Short...");
				http_set_status_cb(ShowAction);
				YTStreamInfo yt;
				bool ok = YouTubeResolveStream(swatch, &yt);
				http_set_status_cb(NULL);
				CancelAction();
				if(ok)
				{
					snprintf(loadedFileDisplay, 128, "%s", yt.title[0] ? yt.title : stitle);
					wiiSetUserAgent(yt.userAgent);
					wiiSetAudioStream(yt.audioUrl[0] ? yt.audioUrl : NULL);
					strncpy(loadedFile, yt.videoUrl, 2047);
					loadedFile[2047] = 0;
					strcpy(loadedDevice, "internet");
					int res = LoadNewFile();
					if(res == 1) goto done;
				}
				else
				{
					ErrorPrompt(yt.error[0] ? yt.error : "Error loading Short.");
				}
			}
			else if(scnt == 0)
			{
				const char *he = http_last_error();
				if(he && he[0]) {
					char emsg[160];
					snprintf(emsg, sizeof(emsg), "No YouTube Shorts found (%s).", he);
					ErrorPrompt(emsg);
				} else {
					ErrorPrompt("No YouTube Shorts found.");
				}
			}
			continue;
		}
		if(ytPostsRequested)
		{
			ytPostsRequested = false;
			if(!InitializeNetwork(false))
			{
				ErrorPrompt("Unable to initialize network!");
				continue;
			}
			ShowAction("Loading Community Posts...");
			YTVideoCard pcards[18];
			int pcnt = YouTubeGetGlobalPosts(pcards, 18);
			CancelAction();
			if(pcnt > 0)
			{
				char pvid[32] = {0}, ptitle[128] = {0};
				ShowYouTubeCardGrid("Community Posts", NULL, pcards, pcnt, pvid, sizeof(pvid), ptitle, sizeof(ptitle), false);
			}
			else
			{
				ErrorPrompt("Could not load Community Posts.");
			}
			continue;
		}
		if(ytRailFeedQuery[0])
		{
			char fq[96], ft[64];
			strcpy(fq, ytRailFeedQuery);
			strcpy(ft, ytRailFeedTitle);
			ytRailFeedQuery[0] = 0;
			ytRailFeedTitle[0] = 0;
			if(!InitializeNetwork(false))
			{
				CloseStartupLogoSplash();
				ErrorPrompt("Unable to initialize network!");
				continue;
			}
			if(!g_startupSplashWin) ShowAction("Loading...");
			const int kMaxFeed = 48;
			static YTVideoCard *cards = NULL;
			if(!cards) cards = (YTVideoCard *)mem2_malloc(sizeof(YTVideoCard) * kMaxFeed, MEM2_OTHER);
			if(!cards) { if(!g_startupSplashWin) CancelAction(); ErrorPrompt("Out of memory."); continue; }
			memset(cards, 0, sizeof(YTVideoCard) * kMaxFeed);
			int cnt = 0;
			if(strcmp(ft, "Recommended") == 0 && YouTubeOAuthIsSignedIn() && WiiSettings.ytSubsOnHome)
			{
				cnt = YouTubeOAuthGetSubscriptionsFeed(cards, kMaxFeed);
				if(cnt > 0) YouTubeSaveCardsCache("home_subs", cards, cnt);
				else cnt = YouTubeLoadCardsCache("home_subs", cards, kMaxFeed);
			}
			if(cnt <= 0)
			{
				cnt = YouTubeSearchCards(fq, cards, kMaxFeed);
				if(strcmp(ft, "Recommended") == 0) {
					if(cnt > 0) YouTubeSaveCardsCache("home", cards, cnt);
					else cnt = YouTubeLoadCardsCache("home", cards, kMaxFeed);
				}
			}
			if(!g_startupSplashWin) CancelAction();
			if(cnt == 0) {
				CloseStartupLogoSplash();
				const char *he = http_last_error();
				char emsg[160];
				if(he && he[0]) snprintf(emsg, sizeof(emsg), "Could not load %s (%s).", ft, he);
				else snprintf(emsg, sizeof(emsg), "Could not load %s.", ft);
				ErrorPrompt(emsg);
			}
			char fvid[32] = {0}, ftitle[128] = {0};
			if(cnt > 0 && ShowYouTubeCardGrid(ft, NULL, cards, cnt, fvid, sizeof(fvid), ftitle, sizeof(ftitle)) && fvid[0])
			{
				g_wtQueueCount = 0; g_wtQueueIdx = -1;
				for(int qi = 0; qi < cnt && qi < 18; qi++) {
					if(strlen(cards[qi].videoId) == 11) {
						strncpy(g_wtQueueIds[g_wtQueueCount], cards[qi].videoId, 15); g_wtQueueIds[g_wtQueueCount][15] = 0;
						strncpy(g_wtQueueTitles[g_wtQueueCount], cards[qi].title, 127); g_wtQueueTitles[g_wtQueueCount][127] = 0;
						if(strcmp(cards[qi].videoId, fvid) == 0) g_wtQueueIdx = g_wtQueueCount;
						g_wtQueueCount++;
					}
				}
				/* If user clicked a Channel card (UC...), open their channel videos! */
				if(strncmp(fvid, "UC", 2) == 0 && strlen(fvid) >= 20)
				{
					char cid[32];
					snprintf(cid, sizeof(cid), "%s", fvid);
					YTChannelInfo pubCh;
					memset(&pubCh, 0, sizeof(pubCh));
					snprintf(pubCh.channelId, sizeof(pubCh.channelId), "%s", cid);
					snprintf(pubCh.title, sizeof(pubCh.title), "%s", ftitle);
					fvid[0] = 0;
					if(!ShowYouTubeChannelPage(cid, &pubCh, fvid, sizeof(fvid), ftitle, sizeof(ftitle)) || !fvid[0])
						continue;
				}
				char fwatch[64];
				snprintf(fwatch, sizeof(fwatch), "yt://watch/%s", fvid);
				ShowAction("Loading video...");
				http_set_status_cb(ShowAction);
				YTStreamInfo yt;
				bool ok = YouTubeResolveStream(fwatch, &yt);
				http_set_status_cb(NULL);
				CancelAction();
				if(ok)
				{
					snprintf(loadedFileDisplay, 128, "%s", yt.title[0] ? yt.title : ftitle);
					wiiSetUserAgent(yt.userAgent);
					wiiSetAudioStream(yt.audioUrl[0] ? yt.audioUrl : NULL);
					strncpy(loadedFile, yt.videoUrl, 2047);
					loadedFile[2047] = 0;
					strcpy(loadedDevice, "internet");
					int res = LoadNewFile();
					if(res == 1) goto done;
				}
				else
				{
					ErrorPrompt(yt.error[0] ? yt.error : "Error loading video.");
				}
			}
			continue;
		}
		if(g_wtAutoNextVid[0] && menu == MENU_BROWSE_ONLINEMEDIA)
		{
			char nvid[16], ntitle[128];
			snprintf(nvid, sizeof(nvid), "%s", g_wtAutoNextVid);
			snprintf(ntitle, sizeof(ntitle), "%s", g_wtAutoNextTitle);
			g_wtAutoNextVid[0] = 0; g_wtAutoNextTitle[0] = 0;
			if(WindowPrompt("Up Next", ntitle[0] ? ntitle : nvid, "Play Now", "Cancel") == 1)
			{
				char nwatch[64]; snprintf(nwatch, sizeof(nwatch), "yt://watch/%s", nvid);
				ShowAction("Loading next video...");
				http_set_status_cb(ShowAction);
				YTStreamInfo yt;
				bool ok = YouTubeResolveStream(nwatch, &yt);
				http_set_status_cb(NULL);
				CancelAction();
				if(ok)
				{
					for(int qi = 0; qi < g_wtQueueCount; qi++)
						if(strcmp(g_wtQueueIds[qi], nvid) == 0) { g_wtQueueIdx = qi; break; }
					snprintf(loadedFileDisplay, 128, "%s", yt.title[0] ? yt.title : ntitle);
					wiiSetUserAgent(yt.userAgent);
					wiiSetAudioStream(yt.audioUrl[0] ? yt.audioUrl : NULL);
					strncpy(loadedFile, yt.videoUrl, 2047); loadedFile[2047] = 0;
					strcpy(loadedDevice, "internet");
					if(LoadNewFile() == 1) goto done;
				}
				else ErrorPrompt(yt.error[0] ? yt.error : "Could not load next video.");
			}
			continue;
		}
		if(ytCreateMenuRequested && menu == MENU_BROWSE_ONLINEMEDIA)
		{
			ytCreateMenuRequested = false;
			ShowCreateDropdownDialog();
		}
		if(ytBellRequested && menu == MENU_BROWSE_ONLINEMEDIA)
		{
			ytBellRequested = false;
			char nvid[32] = {0}, ntitle[128] = {0};
			if(ShowNotificationsDialog(nvid, sizeof(nvid), ntitle, sizeof(ntitle)) && nvid[0])
			{
				PlayYouTubeVideoById(nvid, ntitle);
			}
			continue;
		}
		if(ytSubsRequested && menu == MENU_BROWSE_ONLINEMEDIA)
		{
			ytSubsRequested = false;
			char schId[32] = {0}, schTitle[64] = {0};
			if(ShowSubscribedChannelsDialog(schId, sizeof(schId), schTitle, sizeof(schTitle)) && schId[0])
			{
				char cvid[32] = {0}, ctitle[128] = {0};
				if(ShowYouTubeChannelPage(schId, NULL, cvid, sizeof(cvid), ctitle, sizeof(ctitle)) && cvid[0])
					PlayYouTubeVideoById(cvid, ctitle);
			}
			continue;
		}
		if(ytUploadRequested && menu == MENU_BROWSE_ONLINEMEDIA)
		{
			ytUploadRequested = false;
			if(!YouTubeOAuthIsSignedIn()) { ErrorPrompt("Sign in first to upload videos."); continue; }
			static const char *kDirs[] = {"usb1:/wiitube", "usb1:", "sd:/wiitube", "sd:", NULL};
			char foundPaths[8][260]; char foundNames[8][64]; int fcnt = 0;
			for(int d = 0; kDirs[d] && fcnt < 8; d++)
			{
				DIR *dp = opendir(kDirs[d]);
				if(!dp) continue;
				struct dirent *de;
				while((de = readdir(dp)) != NULL && fcnt < 8)
				{
					size_t nl2 = strlen(de->d_name);
					if(nl2 > 4 && strcasecmp(de->d_name + nl2 - 4, ".mp4") == 0)
					{
						snprintf(foundPaths[fcnt], sizeof(foundPaths[fcnt]), "%s/%s", kDirs[d], de->d_name);
						snprintf(foundNames[fcnt], sizeof(foundNames[fcnt]), "%s", de->d_name);
						fcnt++;
					}
				}
				closedir(dp);
			}
			if(fcnt == 0) { ErrorPrompt("No .mp4 files found on USB or SD (try /wiitube/ or root)."); continue; }
			GuiWindow upDlg(screenwidth, screenheight);
			GuiImage uDim(4, 4, (GXColor){0, 0, 0, 195}); uDim.SetScaleX((float)screenwidth / 4.0f); uDim.SetScaleY((float)screenheight / 4.0f); upDlg.Append(&uDim);
			GuiImage uPan(4, 4, (GXColor){24, 24, 28, 255}); uPan.SetScaleX(440.0f / 4.0f); uPan.SetScaleY(320.0f / 4.0f); uPan.SetAlignment(ALIGN_CENTRE, ALIGN_MIDDLE); upDlg.Append(&uPan);
			GuiText uHdr("Upload MP4 to YouTube", 18, (GXColor){255, 255, 255, 255}); uHdr.SetAlignment(ALIGN_CENTRE, ALIGN_MIDDLE); uHdr.SetPosition(0, -134); upDlg.Append(&uHdr);
			GuiButton *uBtn[8] = {NULL}; GuiImage *uBg[8] = {NULL}; GuiImage *uBgO[8] = {NULL}; GuiText *uTxt[8] = {NULL};
			for(int i = 0; i < fcnt; i++)
			{
				uBg[i] = new GuiImage(4, 4, (GXColor){48, 52, 62, 255}); uBg[i]->SetScaleX(380.0f / 4.0f); uBg[i]->SetScaleY(28.0f / 4.0f);
				uBgO[i] = new GuiImage(4, 4, (GXColor){90, 96, 112, 255}); uBgO[i]->SetScaleX(380.0f / 4.0f); uBgO[i]->SetScaleY(28.0f / 4.0f);
				uTxt[i] = new GuiText(foundNames[i], 13, (GXColor){255, 255, 255, 255});
				uBtn[i] = new GuiButton(380, 28); uBtn[i]->SetAlignment(ALIGN_CENTRE, ALIGN_MIDDLE); uBtn[i]->SetPosition(0, -96 + i * 32);
				uBtn[i]->SetImage(uBg[i]); uBtn[i]->SetImageOver(uBgO[i]); uBtn[i]->SetLabel(uTxt[i]); uBtn[i]->SetTrigger(trigA); upDlg.Append(uBtn[i]);
			}
			GuiText uCanTxt("Cancel (B)", 14, (GXColor){210, 214, 224, 255}); GuiButton uCanBtn(160, 28);
			uCanBtn.SetAlignment(ALIGN_CENTRE, ALIGN_MIDDLE); uCanBtn.SetPosition(0, 140); uCanBtn.SetLabel(&uCanTxt); uCanBtn.SetTrigger(trigA); uCanBtn.SetTrigger(trigB); upDlg.Append(&uCanBtn);
			SuspendGui(); mainWindow->Append(&upDlg); ResumeGui();
			int pick = -1;
			while(pick == -1 && !guiShutdown)
			{
				usleep(THREAD_SLEEP);
				if(uCanBtn.GetState() == STATE_CLICKED) pick = -2;
				for(int i = 0; i < fcnt; i++) if(uBtn[i]->GetState() == STATE_CLICKED) { pick = i; break; }
			}
			SuspendGui(); mainWindow->Remove(&upDlg); ResumeGui();
			for(int i = 0; i < fcnt; i++) { delete uBtn[i]; delete uBg[i]; delete uBgO[i]; delete uTxt[i]; }
			if(pick >= 0)
			{
				char vtitle[104] = {0}; snprintf(vtitle, sizeof(vtitle), "%s", foundNames[pick]);
				char *dot = strrchr(vtitle, '.'); if(dot) *dot = 0;
				if(OnScreenKeyboard(vtitle, 100) && vtitle[0])
				{
					char upVid[24] = {0}, upErr[128] = {0};
					ShowAction("Starting upload...");
					bool ok = YouTubeOAuthUploadVideo(foundPaths[pick], vtitle, "private", upVid, sizeof(upVid), upErr, sizeof(upErr), ShowAction);
					CancelAction();
					if(ok) { char msg[160]; snprintf(msg, sizeof(msg), "Uploaded as private! ID: %s", upVid[0] ? upVid : "ok"); InfoPrompt("Upload Complete", msg); }
					else ErrorPrompt(upErr[0] ? upErr : "Upload failed.");
				}
			}
			continue;
		}
		if(ytAccountRequested && menu == MENU_BROWSE_ONLINEMEDIA)
		{
			ytAccountRequested = false;
			if(YouTubeOAuthIsSignedIn())
			{
				const YTChannelInfo *ch = YouTubeOAuthGetChannel();
				if(!ch && InitializeNetwork(false))
				{
					YTChannelInfo tmp;
					if(YouTubeOAuthFetchChannel(&tmp))
					{
						ch = YouTubeOAuthGetChannel();
						UpdateAccountButton();
					}
				}
				const char *acctTitle = (ch && ch->title[0]) ? ch->title : "YouTube Account";
				int act = WindowPrompt(acctTitle, "Choose an option:", "Profile", "Sign Out");
				if(act == 1)
				{
					if(!ch && InitializeNetwork(false))
					{
						ShowAction("Loading channel profile...");
						YTChannelInfo tmp;
						YouTubeOAuthFetchChannel(&tmp);
						CancelAction();
						ch = YouTubeOAuthGetChannel();
						UpdateAccountButton();
					}
					if(ch && ch->title[0])
					{
						char pVid[32] = {0}, pTitle[128] = {0};
						if(ShowYouTubeChannelPage(ch->channelId, ch, pVid, sizeof(pVid), pTitle, sizeof(pTitle)) && pVid[0])
						{
							char pwatch[64];
							snprintf(pwatch, sizeof(pwatch), "yt://watch/%s", pVid);
							ShowAction("Loading video...");
							http_set_status_cb(ShowAction);
							YTStreamInfo yt;
							bool ok = YouTubeResolveStream(pwatch, &yt);
							http_set_status_cb(NULL);
							CancelAction();
							if(ok)
							{
								snprintf(loadedFileDisplay, 128, "%s", yt.title[0] ? yt.title : pTitle);
								wiiSetUserAgent(yt.userAgent);
								wiiSetAudioStream(yt.audioUrl[0] ? yt.audioUrl : NULL);
								strncpy(loadedFile, yt.videoUrl, 2047);
								loadedFile[2047] = 0;
								strcpy(loadedDevice, "internet");
								int res = LoadNewFile();
								if(res == 1) goto done;
							}
							else
							{
								ErrorPrompt(yt.error[0] ? yt.error : "Error loading channel video.");
							}
						}
					}
					else
					{
						ErrorPrompt("Could not load YouTube channel info.");
					}
				}
				else if(act == 0)
				{
					if(WindowPrompt("Sign Out", "Sign out of YouTube?", "Sign Out", "Cancel") == 1)
					{
						YouTubeOAuthSignOut();
						UpdateAccountButton();
						InfoPrompt("Signed out of YouTube.");
					}
				}
			}
			else if(!YouTubeOAuthLoadConfig())
			{
				if(!InitializeNetwork(false))
					ErrorPrompt("Unable to initialize network!");
				else if(ShowForceSslAuthDialog())
				{
					YTChannelInfo tmp;
					if(YouTubeOAuthFetchChannel(&tmp))
					{
						char msg[160];
						snprintf(msg, sizeof(msg), "Signed in as %s!", tmp.title[0] ? tmp.title : "YouTube User");
						InfoPrompt("Connected", msg);
					}
				}
			}
			else if(!InitializeNetwork(false))
			{
				ErrorPrompt("Unable to initialize network!");
			}
			else
			{
				mainWindow->Append(disabled);
				mainWindow->SetState(STATE_DISABLED);
				ShowAction("Requesting sign-in code...");
				http_set_status_cb(ShowAction);
				YTOAuthDevice dev;
				bool got = YouTubeOAuthRequestDeviceCode(&dev);
				http_set_status_cb(NULL);
				CancelAction();
				mainWindow->Remove(disabled);
				mainWindow->SetState(STATE_DEFAULT);
				if(!got)
				{
					ErrorPrompt(dev.error[0] ? dev.error : "Could not get sign-in code.");
				}
				else
				{
					char promptMsg[320];
					snprintf(promptMsg, sizeof(promptMsg), "Visit: %s\nCode: %s\nAfter approving, click I Signed In.",
						"google.com/device",
						dev.userCode);
					for(;;)
					{
						int btn = WindowPrompt("YouTube Sign In", promptMsg, "I Signed In", "Cancel");
						if(btn != 1)
							break;
						char oerr[128] = {0};
						ShowAction("Checking sign-in...");
						int st = YouTubeOAuthPollToken(&dev, oerr, sizeof(oerr));
						CancelAction();
						if(st == 1)
						{
							YTChannelInfo tmp;
							YouTubeOAuthFetchChannel(&tmp);
							UpdateAccountButton();
							InfoPrompt(tmp.title[0] ? tmp.title : "YouTube", "Signed in to YouTube!");
							break;
						}
						if(st < 0)
						{
							ErrorPrompt(oerr[0] ? oerr : "Sign-in failed.");
							break;
						}
						InfoPrompt("Not approved yet. Approve the code on your phone/PC, then try again.");
					}
				}
			}
		}

		if(ytSearchRequested && menu == MENU_BROWSE_ONLINEMEDIA)
		{
			ytSearchRequested = false;
			char query[100] = {0};
			if(!ShowQuickSearchDialog(query, 100)) query[0] = 0;
			if(query[0] != 0)
			{
				if(!InitializeNetwork(false))
				{
					ErrorPrompt("Unable to initialize network!");
				}
				else
				{
					mainWindow->Append(disabled);
					mainWindow->SetState(STATE_DISABLED);
					mainWindow->Remove(disabled);
					mainWindow->SetState(STATE_DEFAULT);
					strcpy(ytRailFeedQuery, query);
					snprintf(ytRailFeedTitle, sizeof(ytRailFeedTitle), "Search: %.40s", query);
				}
			}
		}

		// update file browser based on arrow buttons
		// request guiShutdown if A button pressed on a file
		for(int i=0; i<pagesize; i++)
		{
			if(fileBrowser->fileList[i]->GetState() == STATE_CLICKED)
			{
				fileBrowser->fileList[i]->ResetState();

				// Direct YouTube InnerTube navigation & playback (no PC proxy)
				if(browser.selIndex && browser.selIndex->file && IsYouTubeUri(browser.selIndex->file))
				{
					char ytUri[256];
					strncpy(ytUri, browser.selIndex->file, sizeof(ytUri)-1);
					ytUri[sizeof(ytUri)-1] = 0;

					if(strcmp(ytUri, "yt://home") == 0)
					{
						YouTubeShowHome();
						fileBrowser->ResetState();
						continue;
					}
					if(strcmp(ytUri, "yt://signout") == 0)
					{
						YouTubeOAuthSignOut();
						UpdateAccountButton();
						InfoPrompt("Signed out of YouTube.");
						YouTubeShowHome();
						fileBrowser->ResetState();
						continue;
					}
					if(strcmp(ytUri, "yt://signin") == 0)
					{
						if(!YouTubeOAuthLoadConfig())
						{
							if(!InitializeNetwork(false))
								ErrorPrompt("Unable to initialize network!");
							else if(ShowForceSslAuthDialog())
							{
								YTChannelInfo tmp;
								if(YouTubeOAuthFetchChannel(&tmp))
								{
									char msg[160];
									snprintf(msg, sizeof(msg), "Signed in as %s!", tmp.title[0] ? tmp.title : "YouTube User");
									InfoPrompt("Connected", msg);
								}
							}
							continue;
						}
						if(!InitializeNetwork(false))
						{
							ErrorPrompt("Unable to initialize network!");
							continue;
						}
						mainWindow->Append(disabled);
						mainWindow->SetState(STATE_DISABLED);
						ShowAction("Requesting sign-in code...");
						http_set_status_cb(ShowAction);
						YTOAuthDevice dev;
						bool got = YouTubeOAuthRequestDeviceCode(&dev);
						http_set_status_cb(NULL);
						CancelAction();
						mainWindow->Remove(disabled);
						mainWindow->SetState(STATE_DEFAULT);
						if(!got)
						{
							ErrorPrompt(dev.error[0] ? dev.error : "Could not get sign-in code.");
							continue;
						}
						char promptMsg[320];
						snprintf(promptMsg, sizeof(promptMsg), "Visit: %s\nCode: %s\nAfter approving, click I Signed In.",
							"google.com/device",
							dev.userCode);
						for(;;)
						{
							int btn = WindowPrompt("YouTube Sign In", promptMsg, "I Signed In", "Cancel");
							if(btn != 1)
								break;
							char oerr[128] = {0};
							ShowAction("Checking sign-in...");
							int st = YouTubeOAuthPollToken(&dev, oerr, sizeof(oerr));
							CancelAction();
							if(st == 1)
							{
								UpdateAccountButton();
								InfoPrompt("Signed in to YouTube!");
								YouTubeShowHome();
								fileBrowser->ResetState();
								break;
							}
							if(st < 0)
							{
								ErrorPrompt(oerr[0] ? oerr : "Sign-in failed.");
								break;
							}
							InfoPrompt("Not approved yet. Approve the code on your phone/PC, then try again.");
						}
						continue;
					}
					if(strcmp(ytUri, "yt://search") == 0)
					{
						char query[100] = {0};
						if(!ShowQuickSearchDialog(query, 100)) continue;
						if(query[0] == 0)
							continue;
						if(!InitializeNetwork(false))
						{
							ErrorPrompt("Unable to initialize network!");
							continue;
						}
						mainWindow->Append(disabled);
						mainWindow->SetState(STATE_DISABLED);
						ShowAction("Searching YouTube...");
						http_set_status_cb(ShowAction);
						int found = YouTubeSearch(query);
						http_set_status_cb(NULL);
						CancelAction();
						mainWindow->Remove(disabled);
						mainWindow->SetState(STATE_DEFAULT);
						if(found <= 0)
						{
							const char *he = http_last_error();
							ErrorPrompt((he && he[0]) ? he : "No YouTube results found.");
						}
						fileBrowser->ResetState();
						continue;
					}
					if(strncmp(ytUri, "yt://feed/", 10) == 0)
					{
						if(!InitializeNetwork(false))
						{
							ErrorPrompt("Unable to initialize network!");
							continue;
						}
						mainWindow->Append(disabled);
						mainWindow->SetState(STATE_DISABLED);
						ShowAction("Loading YouTube...");
						http_set_status_cb(ShowAction);
						int found = YouTubeSearch(ytUri + 10);
						http_set_status_cb(NULL);
						CancelAction();
						mainWindow->Remove(disabled);
						mainWindow->SetState(STATE_DEFAULT);
						if(found <= 0)
						{
							const char *he = http_last_error();
							ErrorPrompt((he && he[0]) ? he : "Could not load YouTube feed.");
						}
						fileBrowser->ResetState();
						continue;
					}
					if(strcmp(ytUri, "yt://remote") == 0)
					{
						if(!InitializeNetwork(false))
						{
							ErrorPrompt("Unable to initialize network!");
							continue;
						}
						char rcode[16] = {0}, rurl[160] = {0}, rerr[128] = {0};
						mainWindow->Append(disabled);
						mainWindow->SetState(STATE_DISABLED);
						ShowAction("Connecting Device Connect...");
						bool rok = YouTubeRemoteCreate(rcode, sizeof(rcode), rurl, sizeof(rurl), rerr, sizeof(rerr));
						CancelAction();
						if(!rok)
						{
							mainWindow->Remove(disabled);
							mainWindow->SetState(STATE_DEFAULT);
							ErrorPrompt(rerr[0] ? rerr : "Device Connect unavailable.");
							continue;
						}
						YouTubeSetActiveRemoteCode(rcode);
						char rvid[24] = {0}, rtitle[128] = {0};
						bool gotVideo = ShowDeviceConnectDialog(rcode, rurl, rvid, sizeof(rvid), rtitle, sizeof(rtitle));
						if(gotVideo)
						{
							char rwatch[64];
							snprintf(rwatch, sizeof(rwatch), "yt://watch/%s", rvid);
							ShowAction("Loading video from phone...");
							http_set_status_cb(ShowAction);
							YTStreamInfo yt;
							bool ok = YouTubeResolveStream(rwatch, &yt);
							http_set_status_cb(NULL);
							CancelAction();
							if(ok)
							{
								snprintf(loadedFileDisplay, 128, "%s", yt.title[0] ? yt.title : (rtitle[0] ? rtitle : "YouTube Video"));
								wiiSetUserAgent(yt.userAgent);
								wiiSetAudioStream(yt.audioUrl[0] ? yt.audioUrl : NULL);
								strncpy(loadedFile, yt.videoUrl, 2047);
								loadedFile[2047] = 0;
								strcpy(loadedDevice, "internet");
								int res = LoadNewFile();
								mainWindow->Remove(disabled);
								mainWindow->SetState(STATE_DEFAULT);
								if(res == 1) goto done;
							}
							else
							{
								mainWindow->Remove(disabled);
								mainWindow->SetState(STATE_DEFAULT);
								ErrorPrompt(yt.error[0] ? yt.error : "Error loading video from phone.");
							}
							continue;
						}
						mainWindow->Remove(disabled);
						mainWindow->SetState(STATE_DEFAULT);
						continue;
					}
					if(strncmp(ytUri, "yt://watch/", 11) == 0)
					{
						if(!InitializeNetwork(false))
						{
							ErrorPrompt("Unable to initialize network!");
							continue;
						}
						mainWindow->Append(disabled);
						mainWindow->SetState(STATE_DISABLED);
						ShowAction("Loading YouTube stream...");
						http_set_status_cb(ShowAction);
						YTStreamInfo yt;
						bool ok = YouTubeResolveStream(ytUri, &yt);
						http_set_status_cb(NULL);
						CancelAction();
						if(ok)
						{
							snprintf(loadedFileDisplay, 128, "%s", yt.title[0] ? yt.title : browser.selIndex->display);
							wiiSetUserAgent(yt.userAgent);
							wiiSetAudioStream(yt.audioUrl[0] ? yt.audioUrl : NULL);
							strncpy(loadedFile, yt.videoUrl, 2047);
							loadedFile[2047] = 0;
							strcpy(loadedDevice, "internet");
							int res = LoadNewFile();
							mainWindow->Remove(disabled);
							mainWindow->SetState(STATE_DEFAULT);
							if(res == 1)
								goto done;
						}
						else
						{
							mainWindow->Remove(disabled);
							mainWindow->SetState(STATE_DEFAULT);
							ErrorPrompt(yt.error[0] ? yt.error : "Error loading YouTube video.");
						}
						continue;
					}
				}

				// check corresponding browser entry
				if(!browser.selIndex || !browser.selIndex->file || browser.selIndex->type == TYPE_FOLDER)
				{
					fileBrowser->SetState(STATE_DISABLED);

					if(!BrowserChangeFolder())
						goto done;

					fileBrowser->ResetState();
					continue;
				}

				if(browser.selIndex->type == TYPE_SEARCH)
				{
					char query[100] = {0};
					char escquery[100*3+1];
					OnScreenKeyboard(query, 100);

					if(query[0] == 0)
						continue;

					strcpy(origname, browser.selIndex->file); // save original URL
					url_escape_string(escquery, query); // escape the string for use in a URL

					//check original url for first asterisk, wildcard
					bool wild = false;
					char *dCh = strstr(browser.selIndex->file, "*");
					if(dCh != NULL)
						wild = true; // append query replacing asterisk
					if(wild) {
						char* loc_ast;
						loc_ast = strrchr(browser.selIndex->file,'*');
						if (loc_ast != NULL)
						*loc_ast = 0;
					}

					// append query to search URL
					char tmp[1024];
					if(wild)
						snprintf(tmp, 1024, "%s%s%s", browser.selIndex->file, escquery, dCh+1);
					else
						snprintf(tmp, 1024, "%s%s", browser.selIndex->file, escquery);
					mem2_free(browser.selIndex->file, MEM2_BROWSER);
					browser.selIndex->file = mem2_strdup(tmp, MEM2_BROWSER);
				}

				// this is a file
				char ext[7];
				GetExt(browser.selIndex->file, ext);
				int numItems = 0;

				/*if(strncmp(browser.selIndex->file, "http://www.youtube.", 19) == 0)
				{
					if(!mainWindow->Find(disabled))
						mainWindow->Append(disabled);
					mainWindow->SetState(STATE_DISABLED);
					ShowAction("Loading...");

					char url[MAXPATHLEN + 1];

					if(LoadYouTubeFile(browser.selIndex->file, url))
					{
						snprintf(loadedFileDisplay, 128, "%s", browser.selIndex->display);
						strcpy(loadedFile, url);
						int res = LoadNewFile();
						strcpy(loadedFile, browser.selIndex->file);
						CancelAction();

						if(res == 1) // loaded a video file
							goto done;
					}
					CancelAction();
					mainWindow->Remove(disabled);
					mainWindow->SetState(STATE_DEFAULT);
					ErrorPrompt("Error loading YouTube file!");
					continue;
				}*/

				// identified as a playlist, or file is an unrecognized audio or video extension or allowed protocol
				// parse as a playlist
				if(!IsAllowedExt(ext) && 
					(browser.selIndex->type == TYPE_PLAYLIST ||
					IsPlaylistExt(ext) || 
					!IsAllowedProtocol(browser.selIndex->file) || 
					((strncmp(browser.selIndex->file, "http:", 5) == 0 || strncmp(browser.selIndex->file, "https:", 6) == 0) && !IsInternetStream(browser.selIndex->file)))
					)
				{
					if(strncmp(browser.selIndex->file, "http:", 5) == 0 || strncmp(browser.selIndex->file, "https:", 6) == 0)
					{
						mainWindow->Append(disabled);
						mainWindow->SetState(STATE_DISABLED);
						ShowAction("Loading...");
					}

					fileBrowser->SetState(STATE_DISABLED);
					numItems = BrowserChangeFolder();

					if(numItems > 1)
					{
						char ext2[7];
						GetExt(browser.first->next->file, ext2);
						// let's load this one file
						if(numItems == 2 && IsPlaylistExt(ext) && !IsPlaylistExt(ext2)) 
						{
							sprintf(loadedFile, browser.first->next->file);
							GetDisplay(browser.first->next, loadedFileDisplay, 128);
							// go up one level
							browser.selIndex = 0;
							BrowserChangeFolder();
							fileBrowser->ResetState();
						}
						else
						{
							CancelAction();
							mainWindow->Remove(disabled);
							mainWindow->SetState(STATE_DEFAULT);
							fileBrowser->ResetState();
							continue;
						}
					}
					else if(browser.selIndex->type != TYPE_FILE)
					{
						CancelAction();
						mainWindow->Remove(disabled);
						mainWindow->SetState(STATE_DEFAULT);

						if(browser.selIndex->type == TYPE_SEARCH)
						{
							strcpy(browser.selIndex->file, origname); // restore original URL
							InfoPrompt("No Results Found", "Your search did not match any media files.");
						}
						fileBrowser->ResetState();
						continue;
					}
				}

				if(numItems == 0)
				{
					if(menuCurrent == MENU_BROWSE_VIDEOS) 
					{
						char aux[1024];
						GetFullPath(browser.selIndex, aux);
						if(strcmp(loadedFile, aux) == 0)
						{
							ResumeMPlayerFile();
							// wait until MPlayer is ready to take control (or return control)
							while(!guiShutdown && controlledbygui != 1)
								usleep(THREAD_SLEEP);

							goto done;
						}
					}

					GetFullPath(browser.selIndex, loadedFile);
					GetDisplay(browser.selIndex, loadedFileDisplay, 128);
				}

				browserMusic.selIndex = MusicPlaylistFindIndex(loadedFile);

				if(!mainWindow->Find(disabled))
					mainWindow->Append(disabled);
				mainWindow->SetState(STATE_DISABLED);

				ShowAction("Loading...");
				int res = LoadNewFile();
				CancelAction();

				if(res == 1) // loaded a video file
					goto done;

				mainWindow->Remove(disabled);
				mainWindow->SetState(STATE_DEFAULT);

				if(res == 2) // loaded an audio-only file
				{
					selectLoadedFile = true;
					FindFile();

					// re-adjust for audio bar, if necessary
					if(pagesize != 8)
					{
						pagesize = 8;
						SuspendGui();
						fileBrowser->ChangeSize(pagesize);
						mainWindow->Remove(&backBtn);
						mainWindow->Append(audiobar);
						
				// Trigger a refresh to avoid audiobar clipping some files.
				//ChangeMenuNoHistory(MENU_BROWSE_ONLINEMEDIA);
				//selectLoadedFile = true;
				//FindFile();
				//UpdateBrowser();
						
						ResumeGui();
						break;
					}
				}
				else if(pagesize == 10 && !VideoImgVisible()) // video is no longer loaded
				{
					// remove back button
					pagesize = 11;
					SuspendGui();
					fileBrowser->ChangeSize(pagesize);
					mainWindow->Remove(&backBtn);
					ResumeGui();
					break;
				}
			}

			if((menu == MENU_BROWSE_ONLINEMEDIA && update_art) || (menu == MENU_BROWSE_ONLINEMEDIA && browser.selIndex != currentIndex)
				|| ((WiiSettings.artwork && (menu == MENU_BROWSE_VIDEOS || menu == MENU_BROWSE_MUSIC)) && browser.selIndex != currentIndex))
			{	
				currentIndex = browser.selIndex;
				thumbIndex = NULL;
				// Tunein dynamic art
				if(!update_art) {
					isTunein = false;
					isYggdrasil = false;
					isAnisonFM = false;
					isCVGM = false;
					artTimer = 0;
					transactionid[0] = 0;
				}
				
				if(WiiSettings.descTxt != NULL) {
				//	WiiSettings.descTxt = NULL; //crashes
					fileInfo->SetText(NULL);
					memset(WiiSettings.descTxt, 0, sizeof(WiiSettings.descTxt));
				}
				if(WiiSettings.yearNum != NULL) {
				//	WiiSettings.yearNum = NULL;
					fileYear->SetText(NULL);
					memset(WiiSettings.yearNum, 0, sizeof(WiiSettings.yearNum));
				}
				
			//	ShowAreaInfo(MEM2_DESC);
				//ClearMem2Area(MEM2_DESC);

				if(currentIndex && currentIndex->image)
				{
					char ext[7];
					GetExt(currentIndex->image, ext);
					if(IsImageExt(ext))	thumbIndex = browser.selIndex;
				}
				thumbLoad = true;
				update_art = false;
			}
		}
		//timer for banner ss
		

		if(backBtn.GetState() == STATE_CLICKED)
		{
			backBtn.ResetState();
			ResumeMPlayerFile(); // go back to MPlayer

			// wait until MPlayer is ready to take control (or return control)
			while(!guiShutdown && controlledbygui != 1)
				usleep(THREAD_SLEEP);
		}

		if(playlistAddBtn.GetState() == STATE_CLICKED)
		{
			playlistAddBtn.ResetState();
			BROWSERENTRY *addIndex = browser.selIndex;

			if(addIndex && addIndex != browser.first)
			{
				if(addIndex->icon == ICON_FILE_CHECKED || 
					addIndex->icon == ICON_FOLDER_CHECKED)
				{
					MusicPlaylistDequeue(addIndex);
				}
				else
				{
					ShowAction("Adding files to playlist...");
					MusicPlaylistEnqueue(addIndex);
					CancelAction();
				}
				fileBrowser->TriggerUpdate();
			}
		}

		if(playlistResetBtn.GetState() == STATE_CLICKED)
		{
			playlistResetBtn.ResetState();

			ResetMusic();

			if ((browser.dir[0] != 0)
			    && (strcmp(browser.first->display, "Exit Playlist") == 0))
			{
				fileBrowser->SetState(STATE_DISABLED);
				browser.selIndex = browser.first;
				if(!BrowserChangeFolder())
				{
					CancelAction();
					mainWindow->Remove(disabled);
					mainWindow->SetState(STATE_DEFAULT);
					goto done;
				}
			}
			fileBrowser->ResetState();
			CancelAction();
			mainWindow->Remove(disabled);
			mainWindow->SetState(STATE_DEFAULT);
		}

		if(!mainWindow->Find(audiobar))
			continue; // updating audio bar elements is not required

		if(audiobarPauseBtn->GetState() == STATE_CLICKED)
		{
			audiobarPauseBtn->ResetState();

			if(wiiAudioOnly())
			{
				wiiPause();
			}
			else if(browserMusic.numEntries > 0)
			{
				// start playlist
				if(!mainWindow->Find(disabled))
					mainWindow->Append(disabled);
				mainWindow->SetState(STATE_DISABLED);
				ShowAction("Loading...");

				FindNextFile(false);
				LoadNewFile();

				CancelAction();
				mainWindow->Remove(disabled);
				mainWindow->SetState(STATE_DEFAULT);
			}
		}

		if(!wiiIsPlaying() || wiiIsPaused() || !wiiAudioOnly())
		{
			if(play != 1)
			{
				audiobarPauseImg->SetImage(actionbarPlay);
				audiobarPauseTip->SetText("Play");
				play = 1;
			}
		}
		else
		{
			if(play != 0)
			{
				audiobarPauseImg->SetImage(actionbarPause);
				audiobarPauseTip->SetText("Pause");
				play = 0;
			}
		}

		if(wiiAudioOnly() || (browserMusic.numEntries > 0 && menu == MENU_BROWSE_MUSIC))
		{
			if(audiobarPauseBtn->GetAlpha() == 128 || audiobarPauseBtn->GetState() == STATE_DISABLED)
			{
				audiobarPauseBtn->SetState(STATE_DEFAULT);
				audiobarPauseBtn->SetAlpha(255);
			}
		}
		else
		{		
			if(audiobarPauseBtn->GetAlpha() == 255 || audiobarPauseBtn->GetState() != STATE_DISABLED)
			{
				audiobarPauseBtn->SetState(STATE_DISABLED);
				audiobarPauseBtn->SetAlpha(128);
			}
		}
		
		if(wiiAudioOnly())
		{
			if(wiiGetTimeLength() > 0)
			{
				if(audiobarProgressBtn->GetAlpha() == 128)
				{
					audiobarProgressBtn->SetState(STATE_DEFAULT);
					audiobarProgressBtn->SetAlpha(255);
				}
			}
			else
			{
				if(audiobarProgressBtn->GetState() != STATE_DISABLED)
				{
					audiobarProgressBtn->SetState(STATE_DISABLED);
					audiobarProgressBtn->SetAlpha(128);
					audiobarProgressLeftImg->SetVisible(false);
					audiobarProgressMidImg->SetTile(0);
					audiobarProgressLineImg->SetVisible(false);
					audiobarProgressRightImg->SetVisible(false);
				}
			}
		}
		else
		{
			if(audiobarProgressBtn->GetAlpha() == 255 || audiobarProgressBtn->GetState() != STATE_DISABLED)
			{
				audiobarProgressBtn->SetState(STATE_DISABLED);
				audiobarProgressBtn->SetAlpha(128);
				audiobarProgressLeftImg->SetVisible(false);
				audiobarProgressMidImg->SetTile(0);
				audiobarProgressLineImg->SetVisible(false);
				audiobarProgressRightImg->SetVisible(false);
			}
		}

		if(menu == MENU_BROWSE_ONLINEMEDIA)
			continue;

		if(audiobarPlaylistBtn->GetState() == STATE_CLICKED)
		{
			audiobarPlaylistBtn->ResetState();
			SuspendParseThread();
			MusicPlaylistLoad();
			FindFile();
			fileBrowser->TriggerUpdate();
		}

		if(audiobarBackwardBtn->GetState() == STATE_CLICKED)
		{
			audiobarBackwardBtn->ResetState();
			wiiSeekPos(0);
		}

		if(audiobarForwardBtn->GetState() == STATE_CLICKED)
		{
			audiobarForwardBtn->ResetState();

			if(browserMusic.numEntries > 0)
			{
				if(wiiAudioOnly())
				{
					StopMPlayerFile(); // end this song
					while(controlledbygui == 2) // wait for song to end
						usleep(THREAD_SLEEP);
					FindNextFile(true); // find next song
				}
				else
				{
					// start playlist
					if(!mainWindow->Find(disabled))
						mainWindow->Append(disabled);
					mainWindow->SetState(STATE_DISABLED);
					ShowAction("Loading...");

					FindNextFile(false);
					LoadNewFile();

					CancelAction();
					mainWindow->Remove(disabled);
					mainWindow->SetState(STATE_DEFAULT);
				}
			}
		}

		if(audiobarModeBtn->GetState() == STATE_CLICKED)
		{
			audiobarModeBtn->ResetState();
			WiiSettings.playOrder++;
			if(WiiSettings.playOrder > PLAY_THROUGH)
				WiiSettings.playOrder = PLAY_SINGLE;

			UpdateAudiobarModeBtn();
		}

		if(browserMusic.numEntries > 0)
		{
			if(browserMusic.numEntries == 1)
			{
				if(audiobarForwardBtn->GetAlpha() == 255 || audiobarForwardBtn->GetState() != STATE_DISABLED)
				{
					audiobarForwardBtn->SetState(STATE_DISABLED);
					audiobarForwardBtn->SetAlpha(128);
				}
			}
			else if(audiobarForwardBtn->GetAlpha() == 128)
			{
				audiobarForwardBtn->SetState(STATE_DEFAULT);
				audiobarForwardBtn->SetAlpha(255);
			}
		}
		else
		{
			if(audiobarForwardBtn->GetAlpha() == 255 || audiobarForwardBtn->GetState() != STATE_DISABLED)
			{
				audiobarForwardBtn->SetState(STATE_DISABLED);
				audiobarForwardBtn->SetAlpha(128);
			}
		}

		if(wiiAudioOnly())
		{
			audiobarNowPlayingBtn->SetState(STATE_DEFAULT);

			if(wiiGetTimeLength() > 0)
			{
				if(audiobarBackwardBtn->GetAlpha() == 128)
				{
					audiobarBackwardBtn->SetState(STATE_DEFAULT);
					audiobarBackwardBtn->SetAlpha(255);
				}
			}
			else
			{
				if(audiobarBackwardBtn->GetState() != STATE_DISABLED)
				{
					audiobarBackwardBtn->SetState(STATE_DISABLED);
					audiobarBackwardBtn->SetAlpha(128);
				}
			}
		}
		else
		{
			if(audiobarBackwardBtn->GetState() != STATE_DISABLED)
			{
				audiobarBackwardBtn->SetState(STATE_DISABLED);
				audiobarBackwardBtn->SetAlpha(128);
			}

			if(audiobarNowPlayingBtn->IsVisible())
				audiobarNowPlayingBtn->SetVisible(false);
		}
	}
done:
	SuspendParseThread(); // halt parsing
	SuspendGui();
	if(menu == MENU_BROWSE_ONLINEMEDIA || (WiiSettings.artwork && (menu == MENU_BROWSE_VIDEOS || menu == MENU_BROWSE_MUSIC)))
	{
		thumbThreadHalt = 1;
		LWP_JoinThread(thumbthread, NULL);
		thumbthread = LWP_THREAD_NULL;
		mainWindow->Remove(thumbImg);
		delete thumbImg;
		// Prevent year/desc to remain stuck in some cases
		mainWindow->Remove(fileYear);
		mainWindow->Remove(fileInfo);
	}
	mainWindow->Remove(fileBrowser);
	mainWindow->Remove(&upOneLevelBtn);
	delete fileBrowser;
	fileBrowser = NULL;

	if(VideoImgVisible())
		mainWindow->Remove(&backBtn);

	if(menu == MENU_BROWSE_MUSIC || menu == MENU_BROWSE_ONLINEMEDIA)
		mainWindow->Remove(audiobar);

	if(menu == MENU_BROWSE_MUSIC) // remove playlist functionality
	{
		mainWindow->Remove(&playlistAddBtn);
		mainWindow->Remove(&playlistResetBtn);
	}

	if(guiShutdown)
		SaveFolder();
}

static void MenuDVD()
{
	ResumeGui();
	int device = -1;

	if(USBStorage_IsDVD())
	{
		if (ChangeInterface(DEVICE_DVD, -1, SILENT))
			device = DEVICE_DVD;
		else
			device = DEVICE_USB;
	}
	else if (ChangeInterface(DEVICE_DVD, -1, NOTSILENT))
	{
		device = DEVICE_DVD;
	}

	if (device == -1)
	{
		if(menuPrevious == MENU_DVD)
			menuPrevious = MENU_BROWSE_VIDEOS;
		UndoChangeMenu(); // go back to last menu
		return;
	}

	if(!wiiPlayingDVD())
	{
		if(WiiSettings.dvdMenu == 0)
			sprintf(loadedFile, "dvdnav://");
		else
			sprintf(loadedFile, "dvd://"); // e.g. 2|start-end, not working.

		if (device == DEVICE_DVD)
			sprintf(loadedDevice, "/dev/di");
		else
			sprintf(loadedDevice, "/dev/usb");

		sprintf(loadedFileDisplay, "DVD");
		mainWindow->SetState(STATE_DISABLED);
		mainWindow->Append(disabled);
		ShowAction("Loading...");
		ResetVideos();
		DisableVideoImg();
		LoadMPlayerFile();

		// wait until MPlayer is ready to take or return control
		while(!guiShutdown && controlledbygui != 1)
			usleep(THREAD_SLEEP);

		CancelAction();
		SuspendGui();

		if(!guiShutdown) // load failed
		{
			if(menuPrevious == MENU_DVD)
				menuPrevious = MENU_BROWSE_VIDEOS;
			UndoChangeMenu(); // go back to last menu
			mainWindow->Remove(disabled);
			mainWindow->SetState(STATE_DEFAULT);
			ErrorPrompt("Unrecognized DVD format!");
		}
	}
	else
	{
		GuiText backBtnTxt("Resume", 18, (GXColor){255, 255, 255, 255});
		backBtnTxt.SetAlignment(ALIGN_RIGHT, ALIGN_TOP);
		backBtnTxt.SetPosition(-74, 10);
		GuiImage backBtnImg(btnBottom);
		GuiImage backBtnImgOver(btnBottomOver);
		if(screenwidth > 640) {
			backBtnImg.SetScaleX(1.112f);
			backBtnImgOver.SetScaleX(1.112f);
		}
		GuiImage backBtnArrow(arrowRightSmall);
		backBtnArrow.SetAlignment(ALIGN_RIGHT, ALIGN_TOP);
		backBtnArrow.SetPosition(-54, 11);
		GuiButton backBtn(screenwidth, btnBottom->GetHeight());
		backBtn.SetAlignment(ALIGN_LEFT, ALIGN_BOTTOM);
		backBtn.SetPosition(0, 0);
		backBtn.SetLabel(&backBtnTxt);
		backBtn.SetImage(&backBtnImg);
		backBtn.SetImageOver(&backBtnImgOver);
		backBtn.SetIcon(&backBtnArrow);
		backBtn.SetTrigger(trigA);

		SuspendGui();
		mainWindow->Append(&backBtn);
		ResumeGui();

		while(menuCurrent == MENU_DVD && !guiShutdown)
		{
			if(backBtn.GetState() == STATE_CLICKED)
			{
				backBtn.ResetState();
				ResumeMPlayerFile(); // go back to MPlayer

				// wait until MPlayer is ready to take control (or return control)
				while(!guiShutdown && controlledbygui != 1)
					usleep(THREAD_SLEEP);

				break;
			}
			usleep(THREAD_SLEEP);
		}
		CancelAction();
		SuspendGui();
		mainWindow->Remove(&backBtn);
	}
}

static void MenuSettingsGlobal()
{
	int ret;
	int i = 0;
	bool firstRun = true;
	OptionList options;
	memset(&options, 0, sizeof(options));
	char nulo[1] = {'\0'};

	sprintf(options.name[i++], "Language");
	sprintf(options.name[i++], "Volume");
	sprintf(options.name[i++], "File Extensions");
	sprintf(options.name[i++], "Exit Action");
	sprintf(options.name[i++], "Wii Remote Rumble");
	sprintf(options.name[i++], "Sleep Timer");
	sprintf(options.name[i++], "Screensaver Delay");
	sprintf(options.name[i++], "Inactivity Shutdown");
	sprintf(options.name[i++], "Browser Folders");
	sprintf(options.name[i++], "Starting Area");
	sprintf(options.name[i++], "Artwork Viewer");
	sprintf(options.name[i++], "Art Folder");
	sprintf(options.name[i++], "Screensaver Banners");
	sprintf(options.name[i++], "Banner Folder");
	sprintf(options.name[i++], "JPEG Resample");
	sprintf(options.name[i++], "Night Filter");
	sprintf(options.name[i++], "Screen Burn-in Reduction");
	
	if(hide240p)
		sprintf(options.name[i++], nulo);
	else
		sprintf(options.name[i++], "Double Strike");
	
	if(VIDEO_HaveComponentCable() && !hide576p)
		sprintf(options.name[i++], "Force 576p");
	else
		sprintf(options.name[i++], nulo);
	sprintf(options.name[i++], "Enhanced Resolution");

	options.length = i;

	for(i=0; i < options.length; i++)
	{
		if(i < 7) options.value[i][0] = 0;
		options.icon[i] = 0;
	}

	GuiText titleTxt("Settings - Global", 28, (GXColor){255, 255, 255, 255});
	titleTxt.SetAlignment(ALIGN_LEFT, ALIGN_TOP);
	titleTxt.SetPosition(112, 100);

	GuiText backBtnTxt("Go back", 18, (GXColor){255, 255, 255, 255});
	backBtnTxt.SetAlignment(ALIGN_CENTRE, ALIGN_TOP);
	backBtnTxt.SetPosition(-6, 10);
	GuiImage backBtnImg(btnBottom);
	GuiImage backBtnImgOver(btnBottomOver);
	if(screenwidth > 640) {
		backBtnImg.SetScaleX(1.112f);
		backBtnImgOver.SetScaleX(1.112f);
	}
	GuiImage backBtnArrow(arrowRightSmall);
	backBtnArrow.SetAlignment(ALIGN_CENTRE, ALIGN_TOP);
	backBtnArrow.SetPosition(backBtnTxt.GetTextWidth()/2 + 6, 11);
	GuiButton backBtn(screenwidth, btnBottom->GetHeight());
	backBtn.SetAlignment(ALIGN_LEFT, ALIGN_BOTTOM);
	backBtn.SetPosition(0, 0);
	backBtn.SetLabel(&backBtnTxt);
	backBtn.SetImage(&backBtnImg);
	backBtn.SetImageOver(&backBtnImgOver);
	backBtn.SetIcon(&backBtnArrow);
	backBtn.SetTrigger(trigA);
	backBtn.SetTrigger(trigB);

	GuiOptionBrowser optionBrowser(screenwidth-68, 7, &options);
	optionBrowser.SetPosition(68, 150);
	optionBrowser.SetAlignment(ALIGN_LEFT, ALIGN_TOP);

	SuspendGui();
	GuiWindow w(screenwidth, screenheight);
	w.Append(&backBtn);
	mainWindow->Append(&optionBrowser);
	mainWindow->Append(&w);
	mainWindow->Append(&titleTxt);
	ResumeGui();

	int ssDelay[] = { 120, 300, 600, 900, 1800, 3600 };
	int ssNum = sizeof(ssDelay) / sizeof(int);
	int ssDelayNum = 1;

	for(i=0; i < ssNum; i++)
		if(WiiSettings.screensaverDelay == ssDelay[i])
			ssDelayNum = i;

	while(menuCurrent == MENU_SETTINGS_GLOBAL && !guiShutdown)
	{
		usleep(THREAD_SLEEP);

		ret = optionBrowser.GetClickedOption();

		switch (ret)
		{
			case 0:
				switch (WiiSettings.language) {
					case LANG_ENGLISH:
						WiiSettings.language = LANG_SPANISH;
						break;
					case LANG_SPANISH:
						WiiSettings.language = LANG_KOREAN;
						break;
				//	case LANG_FRENCH:
				//		WiiSettings.language = LANG_KOREAN;
				//		break;
					case LANG_KOREAN:
						WiiSettings.language = LANG_ENGLISH;
						break;
				//	case LANG_JAPANESE:
				//		WiiSettings.language = LANG_ENGLISH;
				//		break;
				}
			//WiiSettings.language++;
			/*	if(WiiSettings.language == LANG_GERMAN)
					++WiiSettings.language;
				else if(WiiSettings.language >= LANG_LENGTH)
					WiiSettings.language = 0; */
				break;
			case 1:
				WiiSettings.volume += 10;
				if(WiiSettings.volume > 100)
					WiiSettings.volume = 0;
				wiiSetVolume(WiiSettings.volume);
				break;
			case 2:
				WiiSettings.hideExtensions ^= 1;
				break;
			case 3:
				WiiSettings.exitAction++;
				if(WiiSettings.exitAction > EXIT_LOADER)
					WiiSettings.exitAction = 0;
				break;
			case 4:
				WiiSettings.rumble ^= 1;
				break;
			case 5:
				ResetSleepTimer();
				WiiSettings.sleepTimer += 30;
				if(WiiSettings.sleepTimer > 180)
					WiiSettings.sleepTimer = 0;
				break;
			case 6:
				ssDelayNum++;
				if(ssDelayNum == ssNum) ssDelayNum = 0;
				WiiSettings.screensaverDelay = ssDelay[ssDelayNum];
				break;
			case 7:
				WiiSettings.inactivityShutdown++;
				if(WiiSettings.inactivityShutdown > 8)
					WiiSettings.inactivityShutdown = 0;
				break;
			case 8:
				WiiSettings.lockFolders ^= 1;
				break;
			case 9:
				WiiSettings.startArea++;
				if(WiiSettings.startArea > MENU_BROWSE_ONLINEMEDIA)
					WiiSettings.startArea = MENU_BROWSE_VIDEOS;
				if(WiiSettings.startArea == MENU_DVD && WiiSettings.dvdDisabled)
					WiiSettings.startArea++;
				break;
			case 10:
				WiiSettings.artwork ^= 1;
				break;
			case 11:
				OnScreenKeyboard(WiiSettings.artworkFolder, MAXPATHLEN);
				CleanupPath(WiiSettings.artworkFolder);
				break;
			case 12:
			//	char limit[8];
			//	sprintf(limit, "%04d", WiiSettings.bannerLimit);
				if(WiiSettings.bannerLimit != 0)
					WiiSettings.bannerLimit = 0;
				else
					WiiSettings.bannerLimit = 1;
				
				// count all files so one doesn't need to recall the amount each time
			#if 0
				if(WiiSettings.bannerLimit > 0 && WiiSettings.bannerFolder != NULL) {
					u32 parseVal = ParseJPEG();
					
					if(parseVal > 0)
						sprintf(limit, "%04d", parseVal);
				}
			#endif
			#if 0
				if(OnScreenKeypad(limit, 4, true))
				{
					if(limit[0] == 0)
					{
						WiiSettings.bannerLimit = 0;
					}
					else
					{
						int bannerValue = atoi(limit);
						WiiSettings.bannerLimit = bannerValue;
					}
				}
			#endif
				break;
			case 13:
				OnScreenKeyboard(WiiSettings.bannerFolder, MAXPATHLEN);
				CleanupPath(WiiSettings.bannerFolder);
				break;
			case 14:
				WiiSettings.jpegQuality ^= 1;
				break;
			case 15:
				WiiSettings.night ^= 1;
				if (WiiSettings.night == 1) {
					WiiSettings.videoDf = 0;
					nightfade_cb();
				} else
					nofade_cb();
				break;
			case 16:
				WiiSettings.screenDim ^= 1;
				break;
			case 17:
				if(WiiSettings.force576p == 1) {
					Set576pOff();
					WiiSettings.force576p = 0;
				}
				WiiSettings.doubleStrike ^= 1;
				if(WiiSettings.doubleStrike == 1) {
					SetDoubleStrike();
					WiiSettings.videoDf = 0; // Not necessary but if enabled when 240p gets turned off it will do nothing so reset it
				} else {
					SetDoubleStrikeOff();
					WiiSettings.videoDf = 0;
				}
				if(WiiSettings.viWidth == 1)
						SetVIscale();
					else
						SetVIscaleback();
				break;
			case 18:
				if(WiiSettings.doubleStrike == 1) {
					SetDoubleStrikeOff();
					WiiSettings.doubleStrike = 0;
					WiiSettings.videoDf = 0;
				}
				WiiSettings.force576p ^= 1;
				if(WiiSettings.force576p == 1) {
					Set576p();
				} else {
					Set576pOff();
				}
				if(WiiSettings.viWidth == 1)
						SetVIscale();
					else
						SetVIscaleback();
				break;
			case 19:
				//WiiSettings.tiledRender ^= 1;
				WiiSettings.tiledRender++;
				if (WiiSettings.tiledRender > 2)
					WiiSettings.tiledRender = 0;
				if (WiiSettings.tiledRender == 1)
					wiiSetTiledVar();
				else if (WiiSettings.tiledRender == 2)
					wiiSetTiledAuto();
				else if (!WiiSettings.tiledRender)
					wiiSetTiledOFF();
				break;
		}

		if(ret >= 0 || firstRun)
		{
			firstRun = false;

			switch(WiiSettings.language)
			{
				//case LANG_JAPANESE:				sprintf(options.value[0], "Japanese"); break;
				case LANG_ENGLISH:				sprintf(options.value[0], "English"); break;
				//only support languages that can have all text translated
				//case LANG_GERMAN:				sprintf(options.value[0], "Deutsch"); break;
				//case LANG_FRENCH:				sprintf(options.value[0], "Français"); break;
				case LANG_SPANISH:				sprintf(options.value[0], "Español"); break;
				/*case LANG_ITALIAN:				sprintf(options.value[0], "Italiano"); break;
				case LANG_DUTCH:				sprintf(options.value[0], "Dutch"); break;
				case LANG_SIMP_CHINESE:			sprintf(options.value[0], "Chinese (Simplified)"); break;
				case LANG_TRAD_CHINESE:			sprintf(options.value[0], "Chinese (Traditional)"); break;*/
				case LANG_KOREAN:				sprintf(options.value[0], "Korean"); break;
				/*case LANG_ROMANIAN:				sprintf(options.value[0], "Romanian"); break;
				case LANG_ESTONIAN:				sprintf(options.value[0], "Estonian"); break;
				case LANG_PORTUGUESE: 			sprintf(options.value[0], "Portuguese"); break;
				case LANG_BRAZILIAN_PORTUGUESE: sprintf(options.value[0], "Brazilian Portuguese"); break;
				case LANG_HUNGARIAN:			sprintf(options.value[0], "Hungarian"); break;
				case LANG_POLISH:				sprintf(options.value[0], "Polish"); break;
				case LANG_RUSSIAN:				sprintf(options.value[0], "Russian"); break;
				case LANG_SLOVAK:				sprintf(options.value[0], "Slovak"); break;
				case LANG_TAMIL:				sprintf(options.value[0], "Tamil"); break;
				case LANG_SWEDISH:				sprintf(options.value[0], "Swedish"); break;
				case LANG_DANISH:				sprintf(options.value[0], "Danish"); break;
				case LANG_BULGARIAN:			sprintf(options.value[0], "Bulgarian"); break;*/
			}
			
			sprintf (options.value[1], "%d%%", WiiSettings.volume);
			sprintf(options.value[2], "%s", WiiSettings.hideExtensions ? "Hide" : "Show");

			switch(WiiSettings.exitAction)
			{
				case EXIT_AUTO:		sprintf(options.value[3], "Auto"); break;
				case EXIT_WIIMENU:	sprintf(options.value[3], "Return to Wii Menu"); break;
				case EXIT_POWEROFF:	sprintf(options.value[3], "Power Off Wii"); break;
				case EXIT_LOADER:	sprintf(options.value[3], "Return to Loader"); break;
			}

			sprintf(options.value[4], "%s", WiiSettings.rumble ? "On" : "Off");

			if(WiiSettings.sleepTimer > 0)
				sprintf(options.value[5], "%d %s", WiiSettings.sleepTimer, gettext("min"));
			else
				sprintf(options.value[5], "Off");

			sprintf(options.value[6], "%d %s", (int)(WiiSettings.screensaverDelay/60), gettext("min"));
			
			if(WiiSettings.inactivityShutdown > 0)
				sprintf(options.value[7], "%d %s", WiiSettings.inactivityShutdown, gettext("hours"));
			else
				sprintf(options.value[7], "Off");
			
			sprintf(options.value[8], "%s", WiiSettings.lockFolders ? "Static" : "Use Last Browsed");
			
			switch(WiiSettings.startArea)
			{
				case MENU_BROWSE_VIDEOS: 		sprintf(options.value[9], "Videos"); break;
				case MENU_BROWSE_MUSIC: 		sprintf(options.value[9], "Music"); break;
				case MENU_DVD: 					sprintf(options.value[9], "DVD"); break;
				case MENU_BROWSE_ONLINEMEDIA: 	sprintf(options.value[9], "Online Media"); break;
			}
			
			sprintf(options.value[10], "%s", WiiSettings.artwork ? "On" : "Off");
			snprintf(options.value[11], 60, "%s", WiiSettings.artworkFolder);
			sprintf(options.value[12], "%s, #%04d", WiiSettings.bannerLimit > 0 ?
													"On" : "Off", WiiSettings.bannerLimit);
			snprintf(options.value[13], 60, "%s", WiiSettings.bannerFolder);
			sprintf(options.value[14], "%s", WiiSettings.jpegQuality ? "On" : "Off");
			sprintf(options.value[15], "%s", WiiSettings.night ? "On" : "Off");
			sprintf(options.value[16], "%s", WiiSettings.screenDim ? "On" : "Off");
			sprintf(options.value[17], "%s", WiiSettings.doubleStrike ? "On" : "Off");
			sprintf(options.value[18], "%s", WiiSettings.force576p ? "On" : "Off");
			//sprintf(options.value[16], "%s", WiiSettings.tiledRender ? "On" : "Off");
			switch(WiiSettings.tiledRender)
			{
				case 0:
					sprintf (options.value[19], "Off"); break;
				case 1:
					sprintf (options.value[19], "On"); break;
				case 2:
					sprintf (options.value[19], "Auto"); break;
			}

			optionBrowser.TriggerUpdate();
		}

		if(backBtn.GetState() == STATE_CLICKED)
		{
			ChangeMenuNoHistory(MENU_SETTINGS);
		}
	}
	ChangeLanguage();
	SuspendGui();
	SetSleepTimer();
	mainWindow->Remove(&optionBrowser);
	mainWindow->Remove(&w);
	mainWindow->Remove(&titleTxt);
}

static void ScreenZoomWindowUpdate(void *ptr, float h, float v)
{
	GuiButton *b = (GuiButton *)ptr;
	if(b->GetState() == STATE_CLICKED)
	{
		if (h!=0.0)
			WiiSettings.videoZoomHor = ((int)((WiiSettings.videoZoomHor+h)/fabs(h)+0.5))*fabs(h);
		if (v!=0.0)
			WiiSettings.videoZoomVert = ((int)((WiiSettings.videoZoomVert+v)/fabs(v)+0.5))*fabs(v);

		char zoom[10];
		sprintf(zoom, "%.2f%%", WiiSettings.videoZoomHor*100);
		settingText->SetText(zoom);
		sprintf(zoom, "%.2f%%", WiiSettings.videoZoomVert*100);
		settingText2->SetText(zoom);
		b->ResetState();

	}
}

static void ScreenZoomWindowLeftClick(void *ptr) { ScreenZoomWindowUpdate(ptr, -0.01, 0); }
static void ScreenZoomWindowRightClick(void *ptr) { ScreenZoomWindowUpdate(ptr, +0.01, 0); }
static void ScreenZoomWindowUpClick(void *ptr) { ScreenZoomWindowUpdate(ptr, 0, +0.01); }
static void ScreenZoomWindowDownClick(void *ptr) { ScreenZoomWindowUpdate(ptr, 0, -0.01); }

static void ScreenZoomWindow()
{
	GuiWindow *w = new GuiWindow(200,200);
	w->SetAlignment(ALIGN_CENTRE, ALIGN_MIDDLE);
	
	GuiImageData arrowLeft(arrow_left_png);
	GuiImage arrowLeftImg(&arrowLeft);
	GuiImageData arrowLeftOver(arrow_left_over_png);
	GuiImage arrowLeftOverImg(&arrowLeftOver);
	GuiButton arrowLeftBtn(arrowLeft.GetWidth(), arrowLeft.GetHeight());
	arrowLeftBtn.SetImage(&arrowLeftImg);
	arrowLeftBtn.SetImageOver(&arrowLeftOverImg);
	arrowLeftBtn.SetAlignment(ALIGN_CENTRE, ALIGN_MIDDLE);
	arrowLeftBtn.SetPosition(46, 0);
	arrowLeftBtn.SetTrigger(0, trigA);
	arrowLeftBtn.SetTrigger(1, trigLeft);
	arrowLeftBtn.SetSelectable(false);
	arrowLeftBtn.SetUpdateCallback(ScreenZoomWindowLeftClick);

	GuiImageData arrowRight(arrow_right_png);
	GuiImage arrowRightImg(&arrowRight);
	GuiImageData arrowRightOver(arrow_right_over_png);
	GuiImage arrowRightOverImg(&arrowRightOver);
	GuiButton arrowRightBtn(arrowRight.GetWidth(), arrowRight.GetHeight());
	arrowRightBtn.SetImage(&arrowRightImg);
	arrowRightBtn.SetImageOver(&arrowRightOverImg);
	arrowRightBtn.SetAlignment(ALIGN_CENTRE, ALIGN_MIDDLE);
	arrowRightBtn.SetPosition(136, 0);
	arrowRightBtn.SetTrigger(0, trigA);
	arrowRightBtn.SetTrigger(1, trigRight);
	arrowRightBtn.SetSelectable(false);
	arrowRightBtn.SetUpdateCallback(ScreenZoomWindowRightClick);

	GuiImageData arrowUp(arrow_up_png);
	GuiImage arrowUpImg(&arrowUp);
	GuiImageData arrowUpOver(arrow_up_over_png);
	GuiImage arrowUpOverImg(&arrowUpOver);
	GuiButton arrowUpBtn(arrowUp.GetWidth(), arrowUp.GetHeight());
	arrowUpBtn.SetImage(&arrowUpImg);
	arrowUpBtn.SetImageOver(&arrowUpOverImg);
	arrowUpBtn.SetAlignment(ALIGN_CENTRE, ALIGN_MIDDLE);
	arrowUpBtn.SetPosition(-76, -27);
	arrowUpBtn.SetTrigger(0, trigA);
	arrowUpBtn.SetTrigger(1, trigUp);
	arrowUpBtn.SetSelectable(false);
	arrowUpBtn.SetUpdateCallback(ScreenZoomWindowUpClick);

	GuiImageData arrowDown(arrow_down_png);
	GuiImage arrowDownImg(&arrowDown);
	GuiImageData arrowDownOver(arrow_down_over_png);
	GuiImage arrowDownOverImg(&arrowDownOver);
	GuiButton arrowDownBtn(arrowDown.GetWidth(), arrowDown.GetHeight());
	arrowDownBtn.SetImage(&arrowDownImg);
	arrowDownBtn.SetImageOver(&arrowDownOverImg);
	arrowDownBtn.SetAlignment(ALIGN_CENTRE, ALIGN_MIDDLE);
	arrowDownBtn.SetPosition(-76, 27);
	arrowDownBtn.SetTrigger(0, trigA);
	arrowDownBtn.SetTrigger(1, trigDown);
	arrowDownBtn.SetSelectable(false);
	arrowDownBtn.SetUpdateCallback(ScreenZoomWindowDownClick);

	GuiImageData screenPosition(screen_position_png);
	GuiImage screenPositionImg(&screenPosition);
	screenPositionImg.SetAlignment(ALIGN_CENTRE, ALIGN_MIDDLE);
	screenPositionImg.SetPosition(0, 0);

	settingText = new GuiText(NULL, 20, (GXColor){255, 255, 255, 255});
	settingText2 = new GuiText(NULL, 20, (GXColor){255, 255, 255, 255});
	char zoom[10];
	sprintf(zoom, "%.2f%%", WiiSettings.videoZoomHor*100);
	settingText->SetText(zoom);
	settingText->SetPosition(90, 0);
	sprintf(zoom, "%.2f%%", WiiSettings.videoZoomVert*100);
	settingText2->SetText(zoom);
	settingText2->SetPosition(-76, 0);

	float currentZoomHor = WiiSettings.videoZoomHor;
	float currentZoomVert = WiiSettings.videoZoomVert;

	w->Append(&arrowLeftBtn);
	w->Append(&arrowRightBtn);
	w->Append(&arrowUpBtn);
	w->Append(&arrowDownBtn);
	w->Append(&screenPositionImg);
	w->Append(settingText);
	w->Append(settingText2);

	if(!SettingWindow("Screen Zoom",w))
	{
		// undo changes
		WiiSettings.videoZoomHor = currentZoomHor;
		WiiSettings.videoZoomVert = currentZoomVert;
	}

	delete(w);
	delete(settingText);
	delete(settingText2);
}

static void ScreenPositionWindowUpdate(void *ptr, int x, int y)
{
	GuiButton *b = (GuiButton *)ptr;
	if(b->GetState() == STATE_CLICKED)
	{
		WiiSettings.videoXshift += x;
		WiiSettings.videoYshift += y;

		char shift[10];
		sprintf(shift, "%i, %i", WiiSettings.videoXshift, WiiSettings.videoYshift);
		settingText->SetText(shift);
		b->ResetState();
	}
}

static void ScreenPositionWindowLeftClick(void *ptr) { ScreenPositionWindowUpdate(ptr, -1, 0); }
static void ScreenPositionWindowRightClick(void *ptr) { ScreenPositionWindowUpdate(ptr, +1, 0); }
static void ScreenPositionWindowUpClick(void *ptr) { ScreenPositionWindowUpdate(ptr, 0, -1); }
static void ScreenPositionWindowDownClick(void *ptr) { ScreenPositionWindowUpdate(ptr, 0, +1); }

static void ScreenPositionWindow()
{
	GuiWindow *w = new GuiWindow(120,120);
	w->SetAlignment(ALIGN_CENTRE, ALIGN_MIDDLE);
	w->SetPosition(0, 0);

	GuiImageData arrowLeft(arrow_left_png);
	GuiImage arrowLeftImg(&arrowLeft);
	GuiImageData arrowLeftOver(arrow_left_over_png);
	GuiImage arrowLeftOverImg(&arrowLeftOver);
	GuiButton arrowLeftBtn(arrowLeft.GetWidth(), arrowLeft.GetHeight());
	arrowLeftBtn.SetImage(&arrowLeftImg);
	arrowLeftBtn.SetImageOver(&arrowLeftOverImg);
	arrowLeftBtn.SetAlignment(ALIGN_LEFT, ALIGN_MIDDLE);
	arrowLeftBtn.SetTrigger(0, trigA);
	arrowLeftBtn.SetTrigger(1, trigLeft);
	arrowLeftBtn.SetSelectable(false);
	arrowLeftBtn.SetUpdateCallback(ScreenPositionWindowLeftClick);

	GuiImageData arrowRight(arrow_right_png);
	GuiImage arrowRightImg(&arrowRight);
	GuiImageData arrowRightOver(arrow_right_over_png);
	GuiImage arrowRightOverImg(&arrowRightOver);
	GuiButton arrowRightBtn(arrowRight.GetWidth(), arrowRight.GetHeight());
	arrowRightBtn.SetImage(&arrowRightImg);
	arrowRightBtn.SetImageOver(&arrowRightOverImg);
	arrowRightBtn.SetAlignment(ALIGN_RIGHT, ALIGN_MIDDLE);
	arrowRightBtn.SetTrigger(0, trigA);
	arrowRightBtn.SetTrigger(1, trigRight);
	arrowRightBtn.SetSelectable(false);
	arrowRightBtn.SetUpdateCallback(ScreenPositionWindowRightClick);

	GuiImageData arrowUp(arrow_up_png);
	GuiImage arrowUpImg(&arrowUp);
	GuiImageData arrowUpOver(arrow_up_over_png);
	GuiImage arrowUpOverImg(&arrowUpOver);
	GuiButton arrowUpBtn(arrowUp.GetWidth(), arrowUp.GetHeight());
	arrowUpBtn.SetImage(&arrowUpImg);
	arrowUpBtn.SetImageOver(&arrowUpOverImg);
	arrowUpBtn.SetAlignment(ALIGN_CENTRE, ALIGN_TOP);
	arrowUpBtn.SetTrigger(0, trigA);
	arrowUpBtn.SetTrigger(1, trigUp);
	arrowUpBtn.SetSelectable(false);
	arrowUpBtn.SetUpdateCallback(ScreenPositionWindowUpClick);

	GuiImageData arrowDown(arrow_down_png);
	GuiImage arrowDownImg(&arrowDown);
	GuiImageData arrowDownOver(arrow_down_over_png);
	GuiImage arrowDownOverImg(&arrowDownOver);
	GuiButton arrowDownBtn(arrowDown.GetWidth(), arrowDown.GetHeight());
	arrowDownBtn.SetImage(&arrowDownImg);
	arrowDownBtn.SetImageOver(&arrowDownOverImg);
	arrowDownBtn.SetAlignment(ALIGN_CENTRE, ALIGN_BOTTOM);
	arrowDownBtn.SetTrigger(0, trigA);
	arrowDownBtn.SetTrigger(1, trigDown);
	arrowDownBtn.SetSelectable(false);
	arrowDownBtn.SetUpdateCallback(ScreenPositionWindowDownClick);

	GuiImageData screenPosition(screen_position_png);
	GuiImage screenPositionImg(&screenPosition);
	screenPositionImg.SetAlignment(ALIGN_CENTRE, ALIGN_MIDDLE);

	settingText = new GuiText(NULL, 20, (GXColor){0, 0, 0, 255});
	char shift[10];
	sprintf(shift, "%i, %i", WiiSettings.videoXshift, WiiSettings.videoYshift);
	settingText->SetText(shift);

	int currentX = WiiSettings.videoXshift;
	int currentY = WiiSettings.videoYshift;

	w->Append(&arrowLeftBtn);
	w->Append(&arrowRightBtn);
	w->Append(&arrowUpBtn);
	w->Append(&arrowDownBtn);
	w->Append(&screenPositionImg);
	w->Append(settingText);

	if(!SettingWindow("Screen Position",w))
	{
		WiiSettings.videoXshift = currentX; // undo changes
		WiiSettings.videoYshift = currentY;
	}

	delete(w);
	delete(settingText);
}

static void LanguageWindow(char *lang)
{
	GuiWindow promptWindow(556,352);
	promptWindow.SetAlignment(ALIGN_CENTRE, ALIGN_MIDDLE);
	GuiImageData btnOutline(button_png);
	GuiImageData btnOutlineOver(button_over_png);

	GuiImageData dialogBox(dialogue_box_large_png);
	GuiImage dialogBoxImg(&dialogBox);
	dialogBoxImg.SetAlpha(220);

	GuiText titleTxt(NULL, 28, (GXColor){255, 255, 255, 255});

	if(lang == WiiSettings.subtitleLanguage)
		titleTxt.SetText("Subtitle Language");
	else
		titleTxt.SetText("Audio Language");

	titleTxt.SetAlignment(ALIGN_CENTRE, ALIGN_TOP);
	titleTxt.SetPosition(0,18);

	GuiText okBtnTxt("OK", 20, (GXColor){255, 255, 255, 255});
	GuiImage okBtnImg(&btnOutline);
	GuiImage okBtnImgOver(&btnOutlineOver);
	GuiButton okBtn(btnOutline.GetWidth(), btnOutline.GetHeight());

	okBtn.SetAlignment(ALIGN_LEFT, ALIGN_BOTTOM);
	okBtn.SetPosition(20, -25);

	okBtn.SetLabel(&okBtnTxt);
	okBtn.SetImage(&okBtnImg);
	okBtn.SetImageOver(&okBtnImgOver);
	okBtn.SetTrigger(trigA);
	okBtn.SetSelectable(false);
	okBtn.SetEffectGrow();

	GuiText cancelBtnTxt("Cancel", 20, (GXColor){255, 255, 255, 255});
	GuiImage cancelBtnImg(&btnOutline);
	GuiImage cancelBtnImgOver(&btnOutlineOver);
	GuiButton cancelBtn(btnOutline.GetWidth(), btnOutline.GetHeight());
	cancelBtn.SetAlignment(ALIGN_RIGHT, ALIGN_BOTTOM);
	cancelBtn.SetPosition(-20, -25);
	cancelBtn.SetLabel(&cancelBtnTxt);
	cancelBtn.SetImage(&cancelBtnImg);
	cancelBtn.SetImageOver(&cancelBtnImgOver);
	cancelBtn.SetTrigger(trigA);
	cancelBtn.SetSelectable(false);
	cancelBtn.SetEffectGrow();

	int i;
	OptionList options;
	sprintf(options.name[0], "Default");

	for(i=1; i < LANGUAGE_SIZE; i++)
		sprintf(options.name[i], "%s (%s)", languages[i].language, languages[i].abbrev);

	options.length = i;

	for(i=0; i < options.length; i++)
	{
		options.value[i][0] = 0;
		options.icon[i] = 0;
	}

	GuiOptionBrowser optionBrowser(544, 6, &options);
	optionBrowser.SetAlignment(ALIGN_LEFT, ALIGN_TOP);
	optionBrowser.SetPosition(6, 70);
	optionBrowser.TriggerUpdate();

	promptWindow.Append(&dialogBoxImg);
	promptWindow.Append(&titleTxt);
	promptWindow.Append(&optionBrowser);
	promptWindow.Append(&okBtn);
	promptWindow.Append(&cancelBtn);

	SuspendGui();
	mainWindow->SetState(STATE_DISABLED);
	mainWindow->Append(disabled);
	mainWindow->Append(&promptWindow);
	ResumeGui();

	int save = -1;

	while(save == -1)
	{
		usleep(THREAD_SLEEP);

		if(okBtn.GetState() == STATE_CLICKED)
			save = 1;
		else if(cancelBtn.GetState() == STATE_CLICKED)
			save = 0;
		else if(optionBrowser.GetClickedOption() >= 0)
			save = 1;
	}

	if(save && optionBrowser.GetSelectedOption() >= 0)
		strcpy(lang, languages[optionBrowser.GetSelectedOption()].abbrev);

	SuspendGui();
	mainWindow->Remove(&promptWindow);
	mainWindow->Remove(disabled);
	mainWindow->SetState(STATE_DEFAULT);
	ResumeGui();
}

static void MenuSettingsVideos()
{
	int ret;
	int i = 0;
	bool firstRun = true;
	OptionList options;
	char nulo[1] = {'\0'};
	
	sprintf(options.name[i++], "Screen Zoom");
	sprintf(options.name[i++], "Screen Position");
	sprintf(options.name[i++], "Frame Dropping");
	sprintf(options.name[i++], "Aspect Ratio");
	sprintf(options.name[i++], "Cache Fill");
	sprintf(options.name[i++], "Audio Language");
	sprintf(options.name[i++], "Audio Delay");
	sprintf(options.name[i++], "Auto-Resume");
	sprintf(options.name[i++], "Auto-Play Next Video");
	sprintf(options.name[i++], "Skip Backward");
	sprintf(options.name[i++], "Skip Forward");
	sprintf(options.name[i++], "Videos Folder");
    if (CONF_GetAspectRatio() == CONF_ASPECT_16_9)
       sprintf(options.name[i++], nulo);
    else
        sprintf(options.name[i++], "Force Fullscreen in 4:3");
	sprintf(options.name[i++], "Volume Normalizer");
	sprintf(options.name[i++], "Deflicker");
	sprintf(options.name[i++], "Set VI Width to 720");
	sprintf(options.name[i++], "Skip Deblocking Filter");
	//sprintf(options.name[i++], "Delay Frame");

	options.length = i;

	for(i=0; i < options.length; i++)
	{
		options.value[i][0] = 0;
		options.icon[i] = 0;
	}

	GuiText titleTxt("Settings - Videos", 28, (GXColor){255, 255, 255, 255});
	titleTxt.SetAlignment(ALIGN_LEFT, ALIGN_TOP);
	titleTxt.SetPosition(112, 100);

	GuiText backBtnTxt("Go back", 18, (GXColor){255, 255, 255, 255});
	backBtnTxt.SetAlignment(ALIGN_CENTRE, ALIGN_TOP);
	backBtnTxt.SetPosition(-6, 10);
	GuiImage backBtnImg(btnBottom);
	GuiImage backBtnImgOver(btnBottomOver);
	if(screenwidth > 640) {
		backBtnImg.SetScaleX(1.112f);
		backBtnImgOver.SetScaleX(1.112f);
	}
	GuiImage backBtnArrow(arrowRightSmall);
	backBtnArrow.SetAlignment(ALIGN_CENTRE, ALIGN_TOP);
	backBtnArrow.SetPosition(backBtnTxt.GetTextWidth()/2 + 6, 11);
	GuiButton backBtn(screenwidth, btnBottom->GetHeight());
	backBtn.SetAlignment(ALIGN_LEFT, ALIGN_BOTTOM);
	backBtn.SetPosition(0, 0);
	backBtn.SetLabel(&backBtnTxt);
	backBtn.SetImage(&backBtnImg);
	backBtn.SetImageOver(&backBtnImgOver);
	backBtn.SetIcon(&backBtnArrow);
	backBtn.SetTrigger(trigA);
	backBtn.SetTrigger(trigB);

	GuiOptionBrowser optionBrowser(screenwidth-68, 7, &options);
	optionBrowser.SetPosition(68, 150);
	optionBrowser.SetAlignment(ALIGN_LEFT, ALIGN_TOP);

	SuspendGui();
	GuiWindow w(screenwidth, screenheight);
	w.Append(&backBtn);
	mainWindow->Append(&optionBrowser);
	mainWindow->Append(&w);
	mainWindow->Append(&titleTxt);
	ResumeGui();
	
	int skip[] = { 5, 10, 15, 30, 60, 120, 300, 600, 1200 };
	int skipNum = sizeof(skip) / sizeof(int);
	int bwSkip = 0;
	int fwSkip = 2;

	for(i=0; i < skipNum; i++)
	{
		if(WiiSettings.skipBackward == skip[i])
			bwSkip = i;
		if(WiiSettings.skipForward == skip[i])
			fwSkip = i;
	}

	while(menuCurrent == MENU_SETTINGS_VIDEOS && !guiShutdown)
	{
		usleep(THREAD_SLEEP);

		ret = optionBrowser.GetClickedOption();

		switch (ret)
		{
			case 0:
				ScreenZoomWindow();
				break;
			case 1:
				ScreenPositionWindow();
				break;
			case 2:
				WiiSettings.frameDropping++;
				if (WiiSettings.frameDropping > 2)
					WiiSettings.frameDropping = 0;
				break;
			case 3:
				if(WiiSettings.aspectRatio > 2.34)
					WiiSettings.aspectRatio = -2;
				else if(WiiSettings.aspectRatio > 1.84)
					WiiSettings.aspectRatio = 2.35;
				else if(WiiSettings.aspectRatio > 1.77)
					WiiSettings.aspectRatio = 1.85;
				else if(WiiSettings.aspectRatio > 1.32)
					WiiSettings.aspectRatio = 1.7778;
				else if(WiiSettings.aspectRatio > -2.01)
					WiiSettings.aspectRatio = 1.3333;
				else
					WiiSettings.aspectRatio = -2;
				break;
			case 4:
				WiiSettings.cacheFill += 10;
				if (WiiSettings.cacheFill > 100)
					WiiSettings.cacheFill = 10;
				break;
			case 5:
				LanguageWindow(WiiSettings.audioLanguage);
				break;
			case 6:
				char delay[8];
				sprintf(delay, "%.2f", WiiSettings.audioDelay);
				if(OnScreenKeypad(delay, 7, true))
				{
					if(delay[0] == 0)
						WiiSettings.audioDelay = 0;
					else
						WiiSettings.audioDelay = atof(delay);
				}
				break;
			case 7:
				WiiSettings.autoResume ^= 1;
				break;
			case 8:
				//WiiSettings.autoPlayNextVideo ^= 1;
				WiiSettings.autoPlayNextVideo++;
				if (WiiSettings.autoPlayNextVideo > AUTOPLAY_CONTINUOUS)
					WiiSettings.autoPlayNextVideo = AUTOPLAY_OFF;
				break;
			case 9:
				bwSkip++;
				if(bwSkip == skipNum) bwSkip = 0;
				WiiSettings.skipBackward = skip[bwSkip];
				break;
			case 10:
				fwSkip++;
				if(fwSkip == skipNum) fwSkip = 0;
				WiiSettings.skipForward = skip[fwSkip];
				break;
			case 11:
				OnScreenKeyboard(WiiSettings.videosFolder, MAXPATHLEN);
				CleanupPath(WiiSettings.videosFolder);
				break;
			case 12:
				WiiSettings.videoFull ^= 1;
				wiiSetVidFull();
				break;
			case 13:
				WiiSettings.audioNorm += 1;
				if (WiiSettings.audioNorm > 2)
					WiiSettings.audioNorm = 0;
				wiiSetVolNorm();
				/* Only clear filters if they are enabled. */
				if (WiiSettings.audioNorm == 0)
					wiiSetVolNorm0();
				break;
			case 14:
				WiiSettings.videoDf ^= 1;
				if (WiiSettings.night == 1) { // turn off night filter
					nofade_cb();
					WiiSettings.night = 0;
					WiiSettings.videoDf ^= 1;
				}
				if (WiiSettings.doubleStrike == 1) // No df in 240p mode
					WiiSettings.videoDf = 0;
				if (WiiSettings.videoDf == 1)
					SetDf();
				else
					SetDfOff();
				break;
			case 15:
				WiiSettings.viWidth ^= 1;
				if(WiiSettings.viWidth == 1)
					SetVIscale();
				else
					SetVIscaleback();
				break;
			case 16:
				WiiSettings.skipLoop ^= 1;
				break;
		}

		if(ret >= 0 || firstRun)
		{
			firstRun = false;
			sprintf (options.value[0], "%.2f%%, %.2f%%", WiiSettings.videoZoomHor*100, WiiSettings.videoZoomVert*100);
			sprintf (options.value[1], "%d, %d", WiiSettings.videoXshift, WiiSettings.videoYshift);

			switch(WiiSettings.frameDropping)
			{
				case FRAMEDROPPING_AUTO:
					sprintf (options.value[2], "Auto"); break;
				case FRAMEDROPPING_ALWAYS:
					sprintf (options.value[2], "Always"); break;
				case FRAMEDROPPING_DISABLED:
					sprintf (options.value[2], "Disabled"); break;
			}

			if(WiiSettings.aspectRatio > 2.34)
				sprintf (options.value[3], "2.35:1");
			else if(WiiSettings.aspectRatio > 1.84)
				sprintf (options.value[3], "1.85:1");
			else if(WiiSettings.aspectRatio > 1.77)
				sprintf (options.value[3], "16:9");
			else if(WiiSettings.aspectRatio > 1.32)
				sprintf (options.value[3], "4:3");
			else
				sprintf (options.value[3], "Auto");

			sprintf (options.value[4], "%d%%", WiiSettings.cacheFill);
			strcpy(options.value[5], languages[GetLangIndex(WiiSettings.audioLanguage)].language);
			sprintf (options.value[6], "%.1f %s", WiiSettings.audioDelay, gettext("sec"));
			sprintf (options.value[7], "%s", WiiSettings.autoResume ? "On" : "Off");
			//sprintf (options.value[8], "%s", WiiSettings.autoPlayNextVideo ? "On" : "Off");
			switch(WiiSettings.autoPlayNextVideo)
			{
				case AUTOPLAY_OFF:
					sprintf (options.value[8], "Off"); break;
				case AUTOPLAY_ON:
					sprintf (options.value[8], "Through"); break;
				case AUTOPLAY_SHUFFLE:
					sprintf (options.value[8], "Shuffle"); break;
				case AUTOPLAY_LOOP:
					sprintf (options.value[8], "Loop"); break;
				case AUTOPLAY_CONTINUOUS:
					sprintf (options.value[8], "Continuous"); break;
			}

			sprintf (options.value[9], "%d %s", WiiSettings.skipBackward, gettext("sec"));
			sprintf (options.value[10], "%d %s", WiiSettings.skipForward, gettext("sec"));
			snprintf(options.value[11], 60, "%s", WiiSettings.videosFolder);
			sprintf (options.value[12], "%s", WiiSettings.videoFull ? "On" : "Off");
			sprintf (options.value[13], "%d%", WiiSettings.audioNorm);
			sprintf (options.value[14], "%s", WiiSettings.videoDf ? "On" : "Off");
			sprintf (options.value[15], "%s", WiiSettings.viWidth ? "On" : "Off");
			sprintf (options.value[16], "%s", WiiSettings.skipLoop ? "On" : "Off");
			//sprintf (options.value[17], "%d", WiiSettings.videoDelay);

			optionBrowser.TriggerUpdate();
		}

		if(backBtn.GetState() == STATE_CLICKED)
		{
			ChangeMenuNoHistory(MENU_SETTINGS);
		}
	}
	SuspendGui();
	mainWindow->Remove(&optionBrowser);
	mainWindow->Remove(&w);
	mainWindow->Remove(&titleTxt);
}

static void MenuSettingsMusic()
{
	int ret;
	int i = 0;
	bool firstRun = true;
	OptionList options;

	sprintf(options.name[i++], "Play Order");
	sprintf(options.name[i++], "Screensaver Art");
	sprintf(options.name[i++], "Internal Loops");
	sprintf(options.name[i++], "Music Folder");

	options.length = i;
		
	for(i=0; i < options.length; i++)
	{
		options.value[i][0] = 0;
		options.icon[i] = 0;
	}

	GuiText titleTxt("Settings - Music", 28, (GXColor){255, 255, 255, 255});
	titleTxt.SetAlignment(ALIGN_LEFT, ALIGN_TOP);
	titleTxt.SetPosition(112, 100);

	GuiText backBtnTxt("Go back", 18, (GXColor){255, 255, 255, 255});
	backBtnTxt.SetAlignment(ALIGN_CENTRE, ALIGN_TOP);
	backBtnTxt.SetPosition(-6, 10);
	GuiImage backBtnImg(btnBottom);
	GuiImage backBtnImgOver(btnBottomOver);
	if(screenwidth > 640) {
		backBtnImg.SetScaleX(1.112f);
		backBtnImgOver.SetScaleX(1.112f);
	}
	GuiImage backBtnArrow(arrowRightSmall);
	backBtnArrow.SetAlignment(ALIGN_CENTRE, ALIGN_TOP);
	backBtnArrow.SetPosition(backBtnTxt.GetTextWidth()/2 + 6, 11);
	GuiButton backBtn(screenwidth, btnBottom->GetHeight());
	backBtn.SetAlignment(ALIGN_LEFT, ALIGN_BOTTOM);
	backBtn.SetPosition(0, 0);
	backBtn.SetLabel(&backBtnTxt);
	backBtn.SetImage(&backBtnImg);
	backBtn.SetImageOver(&backBtnImgOver);
	backBtn.SetIcon(&backBtnArrow);
	backBtn.SetTrigger(trigA);
	backBtn.SetTrigger(trigB);

	GuiOptionBrowser optionBrowser(screenwidth-68, 7, &options);
	optionBrowser.SetPosition(68, 150);
	optionBrowser.SetAlignment(ALIGN_LEFT, ALIGN_TOP);

	SuspendGui();
	GuiWindow w(screenwidth, screenheight);
	w.Append(&backBtn);
	mainWindow->Append(&optionBrowser);
	mainWindow->Append(&w);
	mainWindow->Append(&titleTxt);
	ResumeGui();

	while(menuCurrent == MENU_SETTINGS_MUSIC && !guiShutdown)
	{
		usleep(THREAD_SLEEP);

		ret = optionBrowser.GetClickedOption();

		switch (ret)
		{
			case 0:
				WiiSettings.playOrder++;
				if(WiiSettings.playOrder > PLAY_THROUGH)
					WiiSettings.playOrder = 0;
				break;
			case 1:
				WiiSettings.screensaverArt++;
				if(WiiSettings.screensaverArt > ART_FULL_ALT)
					WiiSettings.screensaverArt = 0;
				break;
			case 2:
				char limit[8];
				sprintf(limit, "%04d", WiiSettings.nativeLoops);
				if(OnScreenKeypad(limit, 4, true))
				{
					if(limit[0] == 0)
					{
						WiiSettings.nativeLoops = 0;
					}
					else
					{
						int bannerValue = atoi(limit);
						WiiSettings.nativeLoops = bannerValue;
					}
				}
				break;
			case 3:
				OnScreenKeyboard(WiiSettings.musicFolder, MAXPATHLEN);
				CleanupPath(WiiSettings.musicFolder);
				break;
		}

		if(ret >= 0 || firstRun)
		{
			firstRun = false;

			switch(WiiSettings.playOrder)
			{
				case PLAY_SINGLE:		sprintf(options.value[0], "Single"); break;
				case PLAY_CONTINUOUS:	sprintf(options.value[0], "Continuous"); break;
				case PLAY_SHUFFLE:		sprintf(options.value[0], "Shuffle"); break;
				case PLAY_LOOP:			sprintf(options.value[0], "Loop"); break;
				case PLAY_THROUGH:		sprintf(options.value[0], "Through"); break;
			}
			switch(WiiSettings.screensaverArt)
			{
				case ART_NONE:		sprintf(options.value[1], "Off"); break;
				case ART_TOP:		sprintf(options.value[1], "Top"); break;
				case ART_SIDE:		sprintf(options.value[1], "Side"); break;
				case ART_FULL:		sprintf(options.value[1], "Full"); break;
				case ART_FULL_ALT:	sprintf(options.value[1], "Full Alt"); break;
			}
			sprintf(options.value[2], "%04d", WiiSettings.nativeLoops);
			snprintf(options.value[3], 60, "%s", WiiSettings.musicFolder);

			optionBrowser.TriggerUpdate();
		}

		if(backBtn.GetState() == STATE_CLICKED)
		{
			ChangeMenuNoHistory(MENU_SETTINGS);
		}
	}
	SuspendGui();
	mainWindow->Remove(&optionBrowser);
	mainWindow->Remove(&w);
	mainWindow->Remove(&titleTxt);
}

static void MenuSettingsDVD()
{
	int ret;
	int i = 0;
	bool firstRun = true;
	char nulo[1] = {'\0'};
	OptionList options;

	sprintf(options.name[i++], "DVD Menu");
	sprintf(options.name[i++], "DVD Support");
	if(CONF_GetProgressiveScan() && VIDEO_HaveComponentCable())
		sprintf(options.name[i++], "Interlacing");
	else
		sprintf(options.name[i++], nulo);

	options.length = i;

	for(i=0; i < options.length; i++)
	{
		options.value[i][0] = 0;
		options.icon[i] = 0;
	}

	GuiText titleTxt("Settings - DVD", 28, (GXColor){255, 255, 255, 255});
	titleTxt.SetAlignment(ALIGN_LEFT, ALIGN_TOP);
	titleTxt.SetPosition(112, 100);

	GuiText backBtnTxt("Go back", 18, (GXColor){255, 255, 255, 255});
	backBtnTxt.SetAlignment(ALIGN_CENTRE, ALIGN_TOP);
	backBtnTxt.SetPosition(-6, 10);
	GuiImage backBtnImg(btnBottom);
	GuiImage backBtnImgOver(btnBottomOver);
	if(screenwidth > 640) {
		backBtnImg.SetScaleX(1.112f);
		backBtnImgOver.SetScaleX(1.112f);
	}
	GuiImage backBtnArrow(arrowRightSmall);
	backBtnArrow.SetAlignment(ALIGN_CENTRE, ALIGN_TOP);
	backBtnArrow.SetPosition(backBtnTxt.GetTextWidth()/2 + 6, 11);
	GuiButton backBtn(screenwidth, btnBottom->GetHeight());
	backBtn.SetAlignment(ALIGN_LEFT, ALIGN_BOTTOM);
	backBtn.SetPosition(0, 0);
	backBtn.SetLabel(&backBtnTxt);
	backBtn.SetImage(&backBtnImg);
	backBtn.SetImageOver(&backBtnImgOver);
	backBtn.SetIcon(&backBtnArrow);
	backBtn.SetTrigger(trigA);
	backBtn.SetTrigger(trigB);

	GuiOptionBrowser optionBrowser(screenwidth-68, 7, &options);
	optionBrowser.SetPosition(68, 150);
	optionBrowser.SetAlignment(ALIGN_LEFT, ALIGN_TOP);

	SuspendGui();
	GuiWindow w(screenwidth, screenheight);
	w.Append(&backBtn);
	mainWindow->Append(&optionBrowser);
	mainWindow->Append(&w);
	mainWindow->Append(&titleTxt);
	ResumeGui();

	while(menuCurrent == MENU_SETTINGS_DVD && !guiShutdown)
	{
		usleep(THREAD_SLEEP);

		ret = optionBrowser.GetClickedOption();

		switch (ret)
		{
			case 0:
				//WiiSettings.dvdMenu ^= 1;
			/*	++WiiSettings.dvdMenu;
				if(WiiSettings.dvdMenu > 12)
					WiiSettings.dvdMenu = 0;
				*/
				char title[4];
				sprintf(title, "%02d", WiiSettings.dvdMenu);
				if(OnScreenKeypad(title, 2, true))
				{
					if(title[0] == 0)
					{
						WiiSettings.dvdMenu = 0;
					}
					else
					{
						int dvdValue = atoi(title);
						WiiSettings.dvdMenu = dvdValue;
					}
				}
				break;
			case 1:
				WiiSettings.dvdDisabled ^= 1;
				break;
		/*	case 2:
				++WiiSettings.dvdSyncType;
				if(WiiSettings.dvdSyncType > 2)
					WiiSettings.dvdSyncType = 0;
				break;*/
			case 2:
				++WiiSettings.interlaceHandle;
				if(WiiSettings.interlaceHandle > 2)
					WiiSettings.interlaceHandle = 0;
				break;
		}

		if(ret >= 0 || firstRun)
		{
			firstRun = false;
			//sprintf(options.value[0], "%s", WiiSettings.dvdMenu ? "Show" : "Skip to Main Title");
			switch(WiiSettings.dvdMenu)
			{
				case 0:	sprintf(options.value[0], "Show"); break;
				case 1:	sprintf(options.value[0], "Skip to Main Title"); break;
			/*	case 2:	sprintf(options.value[0], "2"); break;
				case 3:	sprintf(options.value[0], "3"); break;
				case 4:	sprintf(options.value[0], "4"); break;
				case 5:	sprintf(options.value[0], "5"); break;
				case 6:	sprintf(options.value[0], "6"); break;
				case 7:	sprintf(options.value[0], "7"); break;
				case 8:	sprintf(options.value[0], "8"); break;
				case 9:	sprintf(options.value[0], "9"); break;
				case 10:sprintf(options.value[0], "10"); break;
				case 11:sprintf(options.value[0], "11"); break;
				case 12:sprintf(options.value[0], "12"); break; */
			}
			if(WiiSettings.dvdMenu > 1)
				sprintf(options.value[0], "%d", WiiSettings.dvdMenu);
			
			sprintf(options.value[1], "%s", WiiSettings.dvdDisabled ? "Disabled" : "Enabled");
		/*	switch(WiiSettings.dvdSyncType)
			{
				case 0:	sprintf(options.value[2], "Mixed"); break;
				case 1:	sprintf(options.value[2], "TFF"); break;
				case 2:	sprintf(options.value[2], "BFF"); break;
			}*/
			switch(WiiSettings.interlaceHandle)
			{
				case 0:	sprintf(options.value[2], "Original"); break;
				case 1:	sprintf(options.value[2], "TV"); break;
				case 2:	sprintf(options.value[2], "Blur"); break;
			}
			optionBrowser.TriggerUpdate();
		}

		if(backBtn.GetState() == STATE_CLICKED)
		{
			ChangeMenuNoHistory(MENU_SETTINGS);
		}
	}
	SuspendGui();
	mainWindow->Remove(&optionBrowser);
	mainWindow->Remove(&w);
	mainWindow->Remove(&titleTxt);

	if(WiiSettings.dvdDisabled)
	{
		dvdBtn->SetVisible(false);
		dvdBtn->SetState(STATE_DISABLED);
		// Keep YouTube TV left-rail layout
	}
	else
	{
		dvdBtn->SetVisible(true);
		dvdBtn->SetState(STATE_DEFAULT);
		// Keep YouTube TV left-rail layout
	}
}

static void MenuSettingsOnlineMedia()
{
	int ret;
	int i = 0;
	bool firstRun = true;
	OptionList options;
	char nulo[1] = {'\0'};

	sprintf(options.name[i++], "Cache Fill");
	if(!hide_onlinemediafolder)
		sprintf(options.name[i++], "Online Media Folder");
	else
		sprintf(options.name[i++], nulo);
	if(isYggdrasil)
		sprintf(options.name[i++], "Yggdrasil Radio");
	else
		sprintf(options.name[i++], nulo);
	if(isAnisonFM)
		sprintf(options.name[i++], "ANISON.FM");
	else
		sprintf(options.name[i++], nulo);
	sprintf(options.name[i++], "Banner Screensaver");
	sprintf(options.name[i++], "Video Quality");
	sprintf(options.name[i++], "Temp Video Cache");
	sprintf(options.name[i++], "Proxy Mode");
	sprintf(options.name[i++], "Proxy Server");
	sprintf(options.name[i++], "Test Server");
	sprintf(options.name[i++], "Install Channel Installer");
	sprintf(options.name[i++], "Watch & Search History");
	sprintf(options.name[i++], "Theme Accent");
	sprintf(options.name[i++], "SponsorBlock Auto-Skip");
	sprintf(options.name[i++], "Auto-Play Next Video");
	sprintf(options.name[i++], "Auto-Load Captions (CC)");
	sprintf(options.name[i++], "Live Tunnel URL");
	sprintf(options.name[i++], "Subs on Recommended");
	sprintf(options.name[i++], "Wii Tube 1.1 Hub");

	options.length = i;

	for(i=0; i < options.length; i++)
	{
		options.value[i][0] = 0;
		options.icon[i] = 0;
	}

	GuiText titleTxt("Settings - Online Media", 28, (GXColor){255, 255, 255, 255});
	titleTxt.SetAlignment(ALIGN_LEFT, ALIGN_TOP);
	titleTxt.SetPosition(112, 100);

	GuiText backBtnTxt("Go back", 18, (GXColor){255, 255, 255, 255});
	backBtnTxt.SetAlignment(ALIGN_CENTRE, ALIGN_TOP);
	backBtnTxt.SetPosition(-6, 10);
	GuiImage backBtnImg(btnBottom);
	GuiImage backBtnImgOver(btnBottomOver);
	if(screenwidth > 640) {
		backBtnImg.SetScaleX(1.112f);
		backBtnImgOver.SetScaleX(1.112f);
	}
	GuiImage backBtnArrow(arrowRightSmall);
	backBtnArrow.SetAlignment(ALIGN_CENTRE, ALIGN_TOP);
	backBtnArrow.SetPosition(backBtnTxt.GetTextWidth()/2 + 6, 11);
	GuiButton backBtn(screenwidth, btnBottom->GetHeight());
	backBtn.SetAlignment(ALIGN_LEFT, ALIGN_BOTTOM);
	backBtn.SetPosition(0, 0);
	backBtn.SetLabel(&backBtnTxt);
	backBtn.SetImage(&backBtnImg);
	backBtn.SetImageOver(&backBtnImgOver);
	backBtn.SetIcon(&backBtnArrow);
	backBtn.SetTrigger(trigA);
	backBtn.SetTrigger(trigB);

	GuiOptionBrowser optionBrowser(screenwidth-68, 7, &options);
	optionBrowser.SetPosition(68, 150);
	optionBrowser.SetAlignment(ALIGN_LEFT, ALIGN_TOP);

	SuspendGui();
	GuiWindow w(screenwidth, screenheight);
	w.Append(&backBtn);
	mainWindow->Append(&optionBrowser);
	mainWindow->Append(&w);
	mainWindow->Append(&titleTxt);
	ResumeGui();

	while(menuCurrent == MENU_SETTINGS_ONLINEMEDIA && !guiShutdown)
	{
		usleep(THREAD_SLEEP);

		ret = optionBrowser.GetClickedOption();

		switch (ret)
		{
			case 0:
				WiiSettings.onlineCacheFill += 5;

				if(WiiSettings.onlineCacheFill > 100)
					WiiSettings.onlineCacheFill = 5;
				break;
			case 1:
				OnScreenKeyboard(WiiSettings.onlinemediaFolder, MAXPATHLEN);
				if(!IsOnlineMediaPath(WiiSettings.onlinemediaFolder))
					CleanupPath(WiiSettings.onlinemediaFolder);
				break;
			case 2:
				++WiiSettings.yggdrasilQuality;
				if(WiiSettings.yggdrasilQuality > 4)
					WiiSettings.yggdrasilQuality = 0;
				
				//thumbs 
			/*	if(WiiSettings.yggdrasilQuality < YGG_HI)
					use_thumbs = true;
				else
					use_thumbs = false; */
				
				artSettingsChanged = true;
				break;
			case 3:
				switch(WiiSettings.anisonfmQuality)
				{
					case ANISON_TUNEIN_ONLY:
						WiiSettings.anisonfmQuality = ANISON_TUNEIN_ANISON;
						artSettingsChanged = true;
						break;
					case ANISON_TUNEIN_ANISON:
						WiiSettings.anisonfmQuality = ANISON_JUST_ANISON;
						artSettingsChanged = true;
						break;
					case ANISON_JUST_ANISON:
						WiiSettings.anisonfmQuality = ANISON_POSTER;
						artSettingsChanged = true;
						break;
					case ANISON_POSTER:
						WiiSettings.anisonfmQuality = ANISON_POSTER_HI;
						artSettingsChanged = true;
						break;
					case ANISON_POSTER_HI:
						WiiSettings.anisonfmQuality = ANISON_TUNEIN_ONLY;
						artSettingsChanged = true;
						break;
				}
				// mix it up by putting 200px covers before posters.
				break;
			case 4:
				WiiSettings.onlineBanners += 1;
				if(WiiSettings.onlineBanners > 1)
					WiiSettings.onlineBanners = 0;
				break;
			case 5:
				WiiSettings.ytQuality += 1;
				if(WiiSettings.ytQuality > 3)
					WiiSettings.ytQuality = 0;
				break;
			case 6:
				WiiSettings.ytDiskCache += 1;
				if(WiiSettings.ytDiskCache > 1)
					WiiSettings.ytDiskCache = 0;
				break;
			case 7:
				WiiSettings.ytUseProxy += 1;
				if(WiiSettings.ytUseProxy > 2)
					WiiSettings.ytUseProxy = 0;
				break;
			case 8:
				OnScreenKeyboard(WiiSettings.ytProxyUrl, sizeof(WiiSettings.ytProxyUrl));
				break;
			case 9:
			{
				if(!InitializeNetwork(false)) { ErrorPrompt("Unable to initialize network!"); break; }
				char pclean[160];
				strncpy(pclean, WiiSettings.ytProxyUrl, sizeof(pclean) - 1);
				pclean[sizeof(pclean) - 1] = 0;
				size_t pl = strlen(pclean);
				while(pl > 0 && (pclean[pl - 1] == '/' || pclean[pl - 1] == ' ')) pclean[--pl] = 0;
				if(pl > 11 && strcmp(pclean + pl - 11, "/api/stream") == 0) { pl -= 11; pclean[pl] = 0; }
				while(pl > 0 && pclean[pl - 1] == '/') pclean[--pl] = 0;
				char hp[192], hbuf[1024];
				snprintf(hp, sizeof(hp), "%s/health", pclean);
				ShowAction("Testing proxy server...");
				u32 hst = 0;
				u32 hn = http_get_auth(hp, "WiiTube/1.0.4.4", NULL, hbuf, sizeof(hbuf), &hst);
				CancelAction();
				if(hn > 0 && hst == 200)
					InfoPrompt("Server Online", "Proxy server is online! Full-length MP4 streaming ready.");
				else
					ErrorPrompt("Proxy server unreachable (will use Direct fallback).");
				break;
			}
			case 10:
			{
				if(!InitializeNetwork(false)) { ErrorPrompt("Unable to initialize network!"); break; }
				char destDir[220] = {0}, cerr[160] = {0};
				ShowAction("Downloading Channel Installer...");
				bool ok = YouTubeInstallChannelInstaller(destDir, sizeof(destDir), cerr, sizeof(cerr));
				CancelAction();
				if(ok)
				{
					char msg[260];
					snprintf(msg, sizeof(msg), "Installed to %s. Both apps are available in Homebrew Channel!", destDir);
					InfoPrompt("Channel Installer Installed", msg);
				}
				else
					ErrorPrompt(cerr[0] ? cerr : "Failed to install Channel Installer.");
				break;
			}
			case 11:
				ShowHistoryManagerDialog();
				break;
			case 12:
				WiiSettings.ytThemeAccent = (WiiSettings.ytThemeAccent + 1) % 5;
				break;
			case 13:
				WiiSettings.ytSponsorBlock = !WiiSettings.ytSponsorBlock;
				break;
			case 14:
				WiiSettings.ytAutoPlay = !WiiSettings.ytAutoPlay;
				break;
			case 15:
				WiiSettings.ytCaptionsEnabled = !WiiSettings.ytCaptionsEnabled;
				break;
			case 16:
				OnScreenKeyboard(WiiSettings.ytLiveUrl, sizeof(WiiSettings.ytLiveUrl));
				break;
			case 17:
				WiiSettings.ytSubsOnHome = !WiiSettings.ytSubsOnHome;
				break;
			case 18:
				ShowWiiTubeHubDialog();
				break;
		}

		if(ret >= 0 || firstRun)
		{
			firstRun = false;

			sprintf (options.value[0], "%d%%", WiiSettings.onlineCacheFill);

			/*if(WiiSettings.youtubeFormat == 5)
				sprintf(options.value[1], "Low (400x240)");
			else if(WiiSettings.youtubeFormat == 43)
				sprintf(options.value[1], "Medium (480x360)");
			else
				sprintf(options.value[1], "High (854x480)");*/

			snprintf(options.value[1], 60, "%s", WiiSettings.onlinemediaFolder);
			
			switch(WiiSettings.yggdrasilQuality)
			{
				case YGG_NONE:			sprintf(options.value[2], "Tunein"); break;
				case YGG_TUNEIN:		sprintf(options.value[2], "Tunein+Yggdrasil"); break;
				case YGG_THUMB:			sprintf(options.value[2], "LQ"); break;
				case YGG_THUMB_LARGE:	sprintf(options.value[2], "HQ"); break;
				case YGG_HI:			sprintf(options.value[2], "Highest Resolution"); break;
			}
			//sprintf (options.value[2], "%d", WiiSettings.yggdrasilQuality);
			
			switch(WiiSettings.anisonfmQuality)
			{
				case ANISON_TUNEIN_ONLY:	sprintf(options.value[3], "Tunein"); break;
				case ANISON_TUNEIN_ANISON:	sprintf(options.value[3], "Tunein+ANISON.FM"); break;
				case ANISON_JUST_ANISON:	sprintf(options.value[3], "Cover 200px"); break;
				case ANISON_POSTER:			sprintf(options.value[3], "Poster 150px"); break;
				case ANISON_POSTER_HI:		sprintf(options.value[3], "Poster 300px"); break;
			}
			//sprintf (options.value[3], "%d", WiiSettings.anisonfmQuality);
			sprintf(options.value[4], "%s", WiiSettings.onlineBanners ? "On" : "Off");
			switch(WiiSettings.ytQuality)
			{
				case 0: sprintf(options.value[5], "144p (Longest)"); break;
				case 1: sprintf(options.value[5], "240p (Low)"); break;
				case 2: sprintf(options.value[5], "360p (Balanced)"); break;
				case 3: sprintf(options.value[5], "480p (High)"); break;
			}
			sprintf(options.value[6], "%s", WiiSettings.ytDiskCache ? "USB/SD (3-Section)" : "Off (RAM Stream)");
			switch(WiiSettings.ytUseProxy)
			{
				case 0: sprintf(options.value[7], "Off (Direct)"); break;
				case 1: sprintf(options.value[7], "Auto (Proxy->Direct)"); break;
				case 2: sprintf(options.value[7], "Proxy Only"); break;
			}
			snprintf(options.value[8], 59, "%s", WiiSettings.ytProxyUrl);
			sprintf(options.value[9], "Ping /health");
			sprintf(options.value[10], "Homebrew App (Optional)");
			sprintf(options.value[11], "View Recent");
			snprintf(options.value[12], 59, "%s", wt_accent_name());
			sprintf(options.value[13], "%s", WiiSettings.ytSponsorBlock ? "On" : "Off");
			sprintf(options.value[14], "%s", WiiSettings.ytAutoPlay ? "On" : "Off");
			sprintf(options.value[15], "%s", WiiSettings.ytCaptionsEnabled ? "On" : "Off");
			snprintf(options.value[16], 59, "%s", WiiSettings.ytLiveUrl);
			sprintf(options.value[17], "%s", WiiSettings.ytSubsOnHome ? "On" : "Off");
			sprintf(options.value[18], "Open");
			optionBrowser.TriggerUpdate();
		}

		if(backBtn.GetState() == STATE_CLICKED)
		{
			ChangeMenuNoHistory(MENU_SETTINGS);
		}
	}
	SuspendGui();
	mainWindow->Remove(&optionBrowser);
	mainWindow->Remove(&w);
	mainWindow->Remove(&titleTxt);
}

static void MenuSettingsNetwork()
{
	int ret;
	int i = 0;
	OptionList options;
	
	// find all currently set SMB/FTP entries
	int map[MAX_OPTIONS];
	
	for(int j=0; j < MAX_SHARES; j++)
	{
		if(WiiSettings.smbConf[j].share[0] != 0)
		{
			options.icon[i] = ICON_SMB;
			options.value[i][0] = 0;
			map[i] = j;

			if(WiiSettings.smbConf[j].displayname[0] != 0)
				sprintf(options.name[i], "%s", WiiSettings.smbConf[j].displayname);
			else
				snprintf(options.name[i], 60, "%s", WiiSettings.smbConf[j].share);
			i++;
		}
	}
	for(int j=0; j < MAX_SHARES; j++)
	{
		if(WiiSettings.ftpConf[j].ip[0] != 0)
		{
			options.icon[i] = ICON_FTP;
			options.value[i][0] = 0;
			map[i] = j + MAX_SHARES;

			if(WiiSettings.ftpConf[j].displayname[0] != 0)
				sprintf(options.name[i], "%s", WiiSettings.ftpConf[j].displayname);
			else
				snprintf(options.name[i], 60, "%s@%s/%s", WiiSettings.ftpConf[j].user, WiiSettings.ftpConf[j].ip, WiiSettings.ftpConf[j].folder);
			i++;
		}
	}

	options.length = i;

	GuiText titleTxt("Settings - Network", 28, (GXColor){255, 255, 255, 255});
	titleTxt.SetAlignment(ALIGN_LEFT, ALIGN_TOP);
	titleTxt.SetPosition(112, 100);

	GuiImageData btnOutline(button_png);
	GuiImageData btnOutlineOver(button_over_png);
	GuiImageData iconSMB(icon_smb_png);
	GuiImageData iconFTP(icon_ftp_png);

	GuiText backBtnTxt("Go back", 18, (GXColor){255, 255, 255, 255});
	backBtnTxt.SetAlignment(ALIGN_CENTRE, ALIGN_TOP);
	backBtnTxt.SetPosition(-6, 10);
	GuiImage backBtnImg(btnBottom);
	GuiImage backBtnImgOver(btnBottomOver);
	if(screenwidth > 640) {
		backBtnImg.SetScaleX(1.112f);
		backBtnImgOver.SetScaleX(1.112f);
	}
	GuiImage backBtnArrow(arrowRightSmall);
	backBtnArrow.SetAlignment(ALIGN_CENTRE, ALIGN_TOP);
	backBtnArrow.SetPosition(backBtnTxt.GetTextWidth()/2 + 6, 11);
	GuiButton backBtn(screenwidth, btnBottom->GetHeight());
	backBtn.SetAlignment(ALIGN_LEFT, ALIGN_BOTTOM);
	backBtn.SetPosition(0, 0);
	backBtn.SetLabel(&backBtnTxt);
	backBtn.SetImage(&backBtnImg);
	backBtn.SetImageOver(&backBtnImgOver);
	backBtn.SetIcon(&backBtnArrow);
	backBtn.SetTrigger(trigA);
	backBtn.SetTrigger(trigB);

	GuiText addsmbBtnTxt("Add SMB Share", 20, (GXColor){255, 255, 255, 255});
	addsmbBtnTxt.SetAlignment(ALIGN_CENTRE, ALIGN_MIDDLE);
	GuiImage addsmbBtnImg(&btnOutline);
	GuiImage addsmbBtnImgOver(&btnOutlineOver);
	GuiButton addsmbBtn(btnOutline.GetWidth(), btnOutline.GetHeight());
	addsmbBtn.SetAlignment(ALIGN_CENTRE, ALIGN_BOTTOM);
	addsmbBtn.SetPosition(-130, -90);
	addsmbBtn.SetLabel(&addsmbBtnTxt);
	addsmbBtn.SetImage(&addsmbBtnImg);
	addsmbBtn.SetImageOver(&addsmbBtnImgOver);
	addsmbBtn.SetTrigger(trigA);
	addsmbBtn.SetEffectGrow();
	
	GuiText addftpBtnTxt("Add FTP Site", 20, (GXColor){255, 255, 255, 255});
	addftpBtnTxt.SetAlignment(ALIGN_CENTRE, ALIGN_MIDDLE);
	GuiImage addftpBtnImg(&btnOutline);
	GuiImage addftpBtnImgOver(&btnOutlineOver);
	GuiButton addftpBtn(btnOutline.GetWidth(), btnOutline.GetHeight());
	addftpBtn.SetAlignment(ALIGN_CENTRE, ALIGN_BOTTOM);
	addftpBtn.SetPosition(130, -90);
	addftpBtn.SetLabel(&addftpBtnTxt);
	addftpBtn.SetImage(&addftpBtnImg);
	addftpBtn.SetImageOver(&addftpBtnImgOver);
	addftpBtn.SetTrigger(trigA);
	addftpBtn.SetEffectGrow();

	GuiOptionBrowser optionBrowser(screenwidth-68, 6, &options);
	optionBrowser.SetPosition(68, 150);
	optionBrowser.SetCol1Position(30);
	optionBrowser.SetAlignment(ALIGN_LEFT, ALIGN_TOP);
	SuspendGui();
	optionBrowser.TriggerUpdate();
	GuiWindow w(screenwidth, screenheight);
	w.Append(&backBtn);
	w.Append(&addsmbBtn);
	w.Append(&addftpBtn);
	if(options.length > 0)
		mainWindow->Append(&optionBrowser);
	mainWindow->Append(&w);
	mainWindow->Append(&titleTxt);
	ResumeGui();

	while(menuCurrent == MENU_SETTINGS_NETWORK && !guiShutdown)
	{
		usleep(THREAD_SLEEP);

		ret = optionBrowser.GetClickedOption();

		if((ret >= 0 && map[ret] < MAX_SHARES) || addsmbBtn.GetState() == STATE_CLICKED)
		{
			if(ret >= 0) netEditIndex = map[ret];
			else netEditIndex = -1;
			ChangeMenuNoHistory(MENU_SETTINGS_NETWORK_SMB);
		}
		else if((ret >= 0 && map[ret] >= MAX_SHARES) || addftpBtn.GetState() == STATE_CLICKED)
		{
			if(ret >= 0) netEditIndex = map[ret] - MAX_SHARES;
			else netEditIndex = -1;
			ChangeMenuNoHistory(MENU_SETTINGS_NETWORK_FTP);
		}

		if(backBtn.GetState() == STATE_CLICKED)
		{
			ChangeMenuNoHistory(MENU_SETTINGS);
		}
	}
	SuspendGui();
	mainWindow->Remove(&optionBrowser);
	mainWindow->Remove(&w);
	mainWindow->Remove(&titleTxt);
}

static void MenuSettingsNetworkSMB()
{
	int ret;
	int i = 0;
	bool firstRun = true;
	OptionList options;
	wchar_t titleStr[100];
	char shareName[100];
	bool ip_failed = false; //try to use disp name for IP lookup

	sprintf(options.name[i++], "Display Name");
	sprintf(options.name[i++], "Share IP");
	sprintf(options.name[i++], "Share Name");
	sprintf(options.name[i++], "Username");
	sprintf(options.name[i++], "Password");

	options.length = i;
	
	for(i=0; i < options.length; i++)
	{
		options.value[i][0] = 0;
		options.icon[i] = 0;
	}
	
	if(netEditIndex < 0)
		sprintf(shareName, "New Share");
	else if(WiiSettings.smbConf[netEditIndex].displayname[0] != 0)
		sprintf(shareName, "%s", WiiSettings.smbConf[netEditIndex].displayname);
	else
		sprintf(shareName, "%s", WiiSettings.smbConf[netEditIndex].share);

	swprintf(titleStr, 100, L"%s - %s", gettext("Settings - Network"), gettext(shareName));

	GuiText titleTxt(NULL, 28, (GXColor){255, 255, 255, 255});
	titleTxt.SetWText(titleStr);
	titleTxt.SetAlignment(ALIGN_LEFT, ALIGN_TOP);
	titleTxt.SetPosition(112, 100);

	GuiImageData btnOutline(button_png);
	GuiImageData btnOutlineOver(button_over_png);

	GuiText backBtnTxt("Go back", 18, (GXColor){255, 255, 255, 255});
	backBtnTxt.SetAlignment(ALIGN_CENTRE, ALIGN_TOP);
	backBtnTxt.SetPosition(-6, 10);
	GuiImage backBtnImg(btnBottom);
	GuiImage backBtnImgOver(btnBottomOver);
	if(screenwidth > 640) {
		backBtnImg.SetScaleX(1.112f);
		backBtnImgOver.SetScaleX(1.112f);
	}
	GuiImage backBtnArrow(arrowRightSmall);
	backBtnArrow.SetAlignment(ALIGN_CENTRE, ALIGN_TOP);
	backBtnArrow.SetPosition(backBtnTxt.GetTextWidth()/2 + 6, 11);
	GuiButton backBtn(screenwidth, btnBottom->GetHeight());
	backBtn.SetAlignment(ALIGN_LEFT, ALIGN_BOTTOM);
	backBtn.SetPosition(0, 0);
	backBtn.SetLabel(&backBtnTxt);
	backBtn.SetImage(&backBtnImg);
	backBtn.SetImageOver(&backBtnImgOver);
	backBtn.SetIcon(&backBtnArrow);
	backBtn.SetTrigger(trigA);
	backBtn.SetTrigger(trigB);
	
	GuiText deleteBtnTxt("Delete", 20, (GXColor){255, 255, 255, 255});
	GuiImage deleteBtnImg(&btnOutline);
	GuiImage deleteBtnImgOver(&btnOutlineOver);
	GuiButton deleteBtn(btnOutline.GetWidth(), btnOutline.GetHeight());
	deleteBtn.SetAlignment(ALIGN_CENTRE, ALIGN_BOTTOM);
	deleteBtn.SetPosition(0, -90);
	deleteBtn.SetLabel(&deleteBtnTxt);
	deleteBtn.SetImage(&deleteBtnImg);
	deleteBtn.SetImageOver(&deleteBtnImgOver);
	deleteBtn.SetTrigger(trigA);
	deleteBtn.SetEffectGrow();

	GuiOptionBrowser optionBrowser(screenwidth-68, 6, &options);
	optionBrowser.SetPosition(68, 150);
	optionBrowser.SetAlignment(ALIGN_LEFT, ALIGN_TOP);

	SuspendGui();
	GuiWindow w(screenwidth, screenheight);
	w.Append(&backBtn);

	if(netEditIndex < 0)
	{
		// find a share to put the data into
		for(i=0; i < MAX_SHARES; i++)
		{
			if(WiiSettings.smbConf[i].share[0] == 0)
			{
				netEditIndex = i;
				break;
			}
		}
	}
	else
	{
		w.Append(&deleteBtn);
	}
	
	mainWindow->Append(&optionBrowser);
	mainWindow->Append(&w);
	mainWindow->Append(&titleTxt);
	ResumeGui();

	while(menuCurrent == MENU_SETTINGS_NETWORK_SMB && !guiShutdown)
	{
		usleep(THREAD_SLEEP);

		ret = optionBrowser.GetClickedOption();

		switch (ret)
		{
			case 0:
				OnScreenKeyboard(WiiSettings.smbConf[netEditIndex].displayname, 40);
				break;

			case 1:
				if(WiiSettings.smbConf[netEditIndex].displayname[0] != 0 && wiiIP[0] != 0)
				{
					u32 useDisp = getipbyname(WiiSettings.smbConf[netEditIndex].displayname);
					u8 oct1 = useDisp >> 24;
					u8 oct2 = useDisp >> 16;
					u8 oct3 = useDisp >> 8;
					u8 oct4 = useDisp;
					//printf("DEV IP: 0x%X,,", useDisp);
					
					if(oct1 == 0 && oct2 == 0 && oct3 == 0 && oct4 == 0) {
						ip_failed = true;
						WiiSettings.smbConf[netEditIndex].ip[0] = 0;
					}
					
					char dispIP[16] = {0};
					sprintf(dispIP, "%d.%d.%d.%d", oct1, oct2, oct3, oct4);
					
					strcpy(WiiSettings.smbConf[netEditIndex].ip, dispIP);
				}
				//if getting the IP from display name failed, IP will be 0.0.0.
				if(WiiSettings.smbConf[netEditIndex].ip[0] == 0 || ip_failed)
				{
					// pre-populate IP
					if(wiiIP[0] != 0)
					{
						strcpy(WiiSettings.smbConf[netEditIndex].ip, wiiIP);
						char *dot = strrchr(WiiSettings.smbConf[netEditIndex].ip,'.');
						if (dot != NULL) *++dot = 0; // strip last octet
					}
				}

				OnScreenKeyboard(WiiSettings.smbConf[netEditIndex].ip, 80);
				break;

			case 2:
				OnScreenKeyboard(WiiSettings.smbConf[netEditIndex].share, 40);
				break;

			case 3:
				OnScreenKeyboard(WiiSettings.smbConf[netEditIndex].user, 20);
				break;

			case 4:
				char tmp[14] = { 0 };
				if(OnScreenKeyboard(tmp, 14))
					strcpy(WiiSettings.smbConf[netEditIndex].pwd, tmp);
				break;
		}

		if(ret >= 0 || firstRun)
		{
			firstRun = false;
			snprintf(options.value[0], 40, "%s", WiiSettings.smbConf[netEditIndex].displayname);
			snprintf(options.value[1], 40, "%s", WiiSettings.smbConf[netEditIndex].ip);
			snprintf(options.value[2], 40, "%s", WiiSettings.smbConf[netEditIndex].share);
			snprintf(options.value[3], 40, "%s", WiiSettings.smbConf[netEditIndex].user);
			sprintf(options.value[4], "********");
			optionBrowser.TriggerUpdate();
		}

		if(backBtn.GetState() == STATE_CLICKED)
		{
			ChangeMenuNoHistory(MENU_SETTINGS_NETWORK);
		}
		if(deleteBtn.GetState() == STATE_CLICKED)
		{
			deleteBtn.ResetState();
			if (WindowPrompt("Delete Share", gettext("Are you sure that you want to delete this share?"), "OK", "Cancel"))
			{
				WiiSettings.smbConf[netEditIndex].displayname[0] = 0;
				WiiSettings.smbConf[netEditIndex].ip[0] = 0;
				WiiSettings.smbConf[netEditIndex].share[0] = 0;
				WiiSettings.smbConf[netEditIndex].user[0] = 0;
				WiiSettings.smbConf[netEditIndex].pwd[0] = 0;
				ChangeMenuNoHistory(MENU_SETTINGS_NETWORK);
			}
		}
	}
	SuspendGui();
	mainWindow->Remove(&optionBrowser);
	mainWindow->Remove(&w);
	mainWindow->Remove(&titleTxt);
	CloseShare(netEditIndex+1);
}

static bool isnumeric(char *str)
{
	while(*str)
	{
		if(!isdigit(*str)) return false;
		str++;
	}
	return true;
}

static void MenuSettingsNetworkFTP()
{
	int ret;
	int i = 0;
	bool firstRun = true;
	OptionList options;
	wchar_t titleStr[100];
	char siteName[100];

	sprintf(options.name[i++], "Display Name");
	sprintf(options.name[i++], "IP");
	sprintf(options.name[i++], "Folder");
	sprintf(options.name[i++], "Username");
	sprintf(options.name[i++], "Password");
	sprintf(options.name[i++], "Port");
	sprintf(options.name[i++], "Mode");

	options.length = i;
		
	for(i=0; i < options.length; i++)
	{
		options.value[i][0] = 0;
		options.icon[i] = 0;
	}

	if(netEditIndex < 0)
		sprintf(siteName, "New Site");
	else if(WiiSettings.ftpConf[netEditIndex].displayname[0] != 0)
		sprintf(siteName, "%s", WiiSettings.ftpConf[netEditIndex].displayname);
	else
		snprintf(siteName, 100, "%s@%s:%d/%s", 
		WiiSettings.ftpConf[netEditIndex].user, 
		WiiSettings.ftpConf[netEditIndex].ip,
		WiiSettings.ftpConf[netEditIndex].port,
		WiiSettings.ftpConf[netEditIndex].folder);

	swprintf(titleStr, 100, L"%s - %s", gettext("Settings - Network"), gettext(siteName));

	GuiText titleTxt(NULL, 28, (GXColor){255, 255, 255, 255});
	titleTxt.SetWText(titleStr);
	titleTxt.SetAlignment(ALIGN_LEFT, ALIGN_TOP);
	titleTxt.SetPosition(112, 100);

	GuiImageData btnOutline(button_png);
	GuiImageData btnOutlineOver(button_over_png);

	GuiText backBtnTxt("Go back", 18, (GXColor){255, 255, 255, 255});
	backBtnTxt.SetAlignment(ALIGN_CENTRE, ALIGN_TOP);
	backBtnTxt.SetPosition(-6, 10);
	GuiImage backBtnImg(btnBottom);
	GuiImage backBtnImgOver(btnBottomOver);
	if(screenwidth > 640) {
		backBtnImg.SetScaleX(1.112f);
		backBtnImgOver.SetScaleX(1.112f);
	}
	GuiImage backBtnArrow(arrowRightSmall);
	backBtnArrow.SetAlignment(ALIGN_CENTRE, ALIGN_TOP);
	backBtnArrow.SetPosition(backBtnTxt.GetTextWidth()/2 + 6, 11);
	GuiButton backBtn(screenwidth, btnBottom->GetHeight());
	backBtn.SetAlignment(ALIGN_LEFT, ALIGN_BOTTOM);
	backBtn.SetPosition(0, 0);
	backBtn.SetLabel(&backBtnTxt);
	backBtn.SetImage(&backBtnImg);
	backBtn.SetImageOver(&backBtnImgOver);
	backBtn.SetIcon(&backBtnArrow);
	backBtn.SetTrigger(trigA);
	backBtn.SetTrigger(trigB);
	
	GuiText deleteBtnTxt("Delete", 20, (GXColor){255, 255, 255, 255});
	GuiImage deleteBtnImg(&btnOutline);
	GuiImage deleteBtnImgOver(&btnOutlineOver);
	GuiButton deleteBtn(btnOutline.GetWidth(), btnOutline.GetHeight());
	deleteBtn.SetAlignment(ALIGN_CENTRE, ALIGN_BOTTOM);
	deleteBtn.SetPosition(0, -90);
	deleteBtn.SetLabel(&deleteBtnTxt);
	deleteBtn.SetImage(&deleteBtnImg);
	deleteBtn.SetImageOver(&deleteBtnImgOver);
	deleteBtn.SetTrigger(trigA);
	deleteBtn.SetEffectGrow();

	int size = 7;

	if(netEditIndex >= 0)
		size = 6;

	GuiOptionBrowser optionBrowser(screenwidth-68, size, &options);
	optionBrowser.SetPosition(68, 150);
	optionBrowser.SetAlignment(ALIGN_LEFT, ALIGN_TOP);

	SuspendGui();
	GuiWindow w(screenwidth, screenheight);
	w.Append(&backBtn);
	
	if(netEditIndex < 0)
	{
		// find a site to put the data into
		for(i=0; i < MAX_SHARES; i++)
		{
			if(WiiSettings.ftpConf[i].ip[0] == 0)
			{
				netEditIndex = i;
				break;
			}
		}
	}
	else
	{
		w.Append(&deleteBtn);
	}
	mainWindow->Append(&optionBrowser);
	mainWindow->Append(&w);
	mainWindow->Append(&titleTxt);
	ResumeGui();

	while(menuCurrent == MENU_SETTINGS_NETWORK_FTP && !guiShutdown)
	{
		usleep(THREAD_SLEEP);

		ret = optionBrowser.GetClickedOption();

		switch (ret)
		{
			case 0:
				OnScreenKeyboard(WiiSettings.ftpConf[netEditIndex].displayname, 40);
				break;
			case 1:
				OnScreenKeyboard(WiiSettings.ftpConf[netEditIndex].ip, 80);
				break;
			case 2:
				OnScreenKeyboard(WiiSettings.ftpConf[netEditIndex].folder, 80);
				break;
			case 3:
				OnScreenKeyboard(WiiSettings.ftpConf[netEditIndex].user, 20);
				break;
			case 4:
				char tmp[20];
				tmp[0] = 0;
				if(OnScreenKeyboard(tmp, 20))
					strcpy(WiiSettings.ftpConf[netEditIndex].pwd, tmp);
				break;
			case 5:
				char tmpPort[6];
				sprintf(tmpPort, "%d", WiiSettings.ftpConf[netEditIndex].port);
				if(OnScreenKeypad(tmpPort, 5))
				{
					if(tmpPort[0] == 0)
						ErrorPrompt("Port cannot be blank!");
					else if(!isnumeric(tmpPort))
						ErrorPrompt("Port is not a number!");
					else
					{
						int port = atoi(tmpPort);
						if(port < 4 || port > 49151)
							ErrorPrompt("Port is outside the allowed range (4-49151)!");
						else
							WiiSettings.ftpConf[netEditIndex].port = port;
					}
				}
				break;
			case 6:
				//WiiSettings.ftpConf[netEditIndex].passive ^= 1;
				break;
		}

		if(ret >= 0 || firstRun)
		{
			firstRun = false;
			snprintf(options.value[0], 40, "%s", WiiSettings.ftpConf[netEditIndex].displayname);
			snprintf(options.value[1], 40, "%s", WiiSettings.ftpConf[netEditIndex].ip);
			snprintf(options.value[2], 40, "%s", WiiSettings.ftpConf[netEditIndex].folder);
			snprintf(options.value[3], 40, "%s", WiiSettings.ftpConf[netEditIndex].user);
			sprintf(options.value[4], "********");
			sprintf(options.value[5], "%d", WiiSettings.ftpConf[netEditIndex].port);
			sprintf(options.value[6], "%s", WiiSettings.ftpConf[netEditIndex].passive ? "Passive" : "Active");
			optionBrowser.TriggerUpdate();
		}

		if(backBtn.GetState() == STATE_CLICKED)
		{
			ChangeMenuNoHistory(MENU_SETTINGS_NETWORK);
		}
		if(deleteBtn.GetState() == STATE_CLICKED)
		{
			deleteBtn.ResetState();
			if (WindowPrompt("Delete Site", gettext("Are you sure that you want to delete this site?"), "OK", "Cancel"))
			{
				WiiSettings.ftpConf[netEditIndex].displayname[0] = 0;
				WiiSettings.ftpConf[netEditIndex].ip[0] = 0;
				WiiSettings.ftpConf[netEditIndex].folder[0] = 0;
				WiiSettings.ftpConf[netEditIndex].user[0] = 0;
				WiiSettings.ftpConf[netEditIndex].pwd[0] = 0;
				WiiSettings.ftpConf[netEditIndex].port = 21;
				WiiSettings.ftpConf[netEditIndex].passive = 0;
				ChangeMenuNoHistory(MENU_SETTINGS_NETWORK);
			}
		}
	}
	SuspendGui();
	mainWindow->Remove(&optionBrowser);
	mainWindow->Remove(&w);
	mainWindow->Remove(&titleTxt);
	CloseFTP(netEditIndex+1);
}

static int GetCodepageIndex()
{
	if(WiiSettings.subtitleCodepage[0] == 0)
		return 0;

	for(int i=1; i < CODEPAGE_SIZE; i++)
		if(strcmp(WiiSettings.subtitleCodepage, codepages[i].cpname) == 0)
			return i;
	return 0;
}

static void CodepageWindow()
{
	GuiWindow promptWindow(556,352);
	promptWindow.SetAlignment(ALIGN_CENTRE, ALIGN_MIDDLE);
	GuiImageData btnOutline(button_png);
	GuiImageData btnOutlineOver(button_over_png);

	GuiImageData dialogBox(dialogue_box_large_png);
	GuiImage dialogBoxImg(&dialogBox);
	dialogBoxImg.SetAlpha(220);

	GuiText titleTxt("Subtitle Codepage", 28, (GXColor){255, 255, 255, 255});
	titleTxt.SetAlignment(ALIGN_CENTRE, ALIGN_TOP);
	titleTxt.SetPosition(0,18);

	GuiText okBtnTxt("OK", 20, (GXColor){255, 255, 255, 255});
	GuiImage okBtnImg(&btnOutline);
	GuiImage okBtnImgOver(&btnOutlineOver);
	GuiButton okBtn(btnOutline.GetWidth(), btnOutline.GetHeight());

	okBtn.SetAlignment(ALIGN_LEFT, ALIGN_BOTTOM);
	okBtn.SetPosition(20, -25);

	okBtn.SetLabel(&okBtnTxt);
	okBtn.SetImage(&okBtnImg);
	okBtn.SetImageOver(&okBtnImgOver);
	okBtn.SetTrigger(trigA);
	okBtn.SetSelectable(false);
	okBtn.SetEffectGrow();

	GuiText cancelBtnTxt("Cancel", 20, (GXColor){255, 255, 255, 255});
	GuiImage cancelBtnImg(&btnOutline);
	GuiImage cancelBtnImgOver(&btnOutlineOver);
	GuiButton cancelBtn(btnOutline.GetWidth(), btnOutline.GetHeight());
	cancelBtn.SetAlignment(ALIGN_RIGHT, ALIGN_BOTTOM);
	cancelBtn.SetPosition(-20, -25);
	cancelBtn.SetLabel(&cancelBtnTxt);
	cancelBtn.SetImage(&cancelBtnImg);
	cancelBtn.SetImageOver(&cancelBtnImgOver);
	cancelBtn.SetTrigger(trigA);
	cancelBtn.SetSelectable(false);
	cancelBtn.SetEffectGrow();

	int i;
	OptionList options;
	sprintf(options.name[0], "Default");

	for(i=1; i < CODEPAGE_SIZE; i++)
		sprintf(options.name[i], "%s (%s)", codepages[i].cpname, codepages[i].language);

	options.length = i;

	for(i=0; i < options.length; i++)
	{
		options.value[i][0] = 0;
		options.icon[i] = 0;
	}

	GuiOptionBrowser optionBrowser(544, 6, &options);
	optionBrowser.SetAlignment(ALIGN_LEFT, ALIGN_TOP);
	optionBrowser.SetPosition(6, 70);
	optionBrowser.TriggerUpdate();

	promptWindow.Append(&dialogBoxImg);
	promptWindow.Append(&titleTxt);
	promptWindow.Append(&optionBrowser);
	promptWindow.Append(&okBtn);
	promptWindow.Append(&cancelBtn);

	SuspendGui();
	mainWindow->SetState(STATE_DISABLED);
	mainWindow->Append(disabled);
	mainWindow->Append(&promptWindow);
	ResumeGui();

	int save = -1;

	while(save == -1)
	{
		usleep(THREAD_SLEEP);

		if(okBtn.GetState() == STATE_CLICKED)
			save = 1;
		else if(cancelBtn.GetState() == STATE_CLICKED)
			save = 0;
		else if(optionBrowser.GetClickedOption() >= 0)
			save = 1;
	}

	if(save && optionBrowser.GetSelectedOption() >= 0)
		strcpy(WiiSettings.subtitleCodepage, codepages[optionBrowser.GetSelectedOption()].cpname);

	SuspendGui();
	mainWindow->Remove(&promptWindow);
	mainWindow->Remove(disabled);
	mainWindow->SetState(STATE_DEFAULT);
	ResumeGui();
}

static void MenuSettingsSubtitles()
{
	int ret;
	int i = 0;
	bool firstRun = true;
	OptionList options;

	sprintf(options.name[i++], "Visibility");
	sprintf(options.name[i++], "Monospaced");
	sprintf(options.name[i++], "Delay");
	sprintf(options.name[i++], "Language");
	sprintf(options.name[i++], "Codepage");
	sprintf(options.name[i++], "Color");
	sprintf(options.name[i++], "Size");

	options.length = i;
		
	for(i=0; i < options.length; i++)
	{
		options.value[i][0] = 0;
		options.icon[i] = 0;
	}

	GuiText titleTxt("Settings - Subtitles", 28, (GXColor){255, 255, 255, 255});
	titleTxt.SetAlignment(ALIGN_LEFT, ALIGN_TOP);
	titleTxt.SetPosition(112, 100);

	GuiText backBtnTxt("Go back", 18, (GXColor){255, 255, 255, 255});
	backBtnTxt.SetAlignment(ALIGN_CENTRE, ALIGN_TOP);
	backBtnTxt.SetPosition(-6, 10);
	GuiImage backBtnImg(btnBottom);
	GuiImage backBtnImgOver(btnBottomOver);
	if(screenwidth > 640) {
		backBtnImg.SetScaleX(1.112f);
		backBtnImgOver.SetScaleX(1.112f);
	}
	GuiImage backBtnArrow(arrowRightSmall);
	backBtnArrow.SetAlignment(ALIGN_CENTRE, ALIGN_TOP);
	backBtnArrow.SetPosition(backBtnTxt.GetTextWidth()/2 + 6, 11);
	GuiButton backBtn(screenwidth, btnBottom->GetHeight());
	backBtn.SetAlignment(ALIGN_LEFT, ALIGN_BOTTOM);
	backBtn.SetPosition(0, 0);
	backBtn.SetLabel(&backBtnTxt);
	backBtn.SetImage(&backBtnImg);
	backBtn.SetImageOver(&backBtnImgOver);
	backBtn.SetIcon(&backBtnArrow);
	backBtn.SetTrigger(trigA);
	backBtn.SetTrigger(trigB);

	GuiOptionBrowser optionBrowser(screenwidth-68, 7, &options);
	optionBrowser.SetPosition(68, 150);
	optionBrowser.SetAlignment(ALIGN_LEFT, ALIGN_TOP);

	SuspendGui();
	GuiWindow w(screenwidth, screenheight);
	w.Append(&backBtn);
	mainWindow->Append(&optionBrowser);
	mainWindow->Append(&w);
	mainWindow->Append(&titleTxt);
	ResumeGui();

	if(!subtitleFontFound)
		InfoPrompt("Subtitle font file not found. Using internal.");

	while(menuCurrent == MENU_SETTINGS_SUBTITLES && !guiShutdown)
	{
		usleep(THREAD_SLEEP);

		ret = optionBrowser.GetClickedOption();

		switch (ret)
		{
			case 0:
				WiiSettings.subtitleVisibility ^= 1;
				break;
			case 1:
				WiiSettings.monofont ^= 1;
				if (WiiSettings.monofont)
					wiiUseAltFont();
				else
					wiiMainFont();
				break;
			case 2:
				char delay[8];
				sprintf(delay, "%.2f", WiiSettings.subtitleDelay);
				if(OnScreenKeypad(delay, 7, true))
				{
					if(delay[0] == 0)
					{
						WiiSettings.subtitleDelay = 0;
					}
					else
					{
						float delayValue = atof(delay);
						if(delayValue >= -60 && delayValue <= 60)
							WiiSettings.subtitleDelay = delayValue;
						else
							ErrorPrompt("Invalid subtitle delay.");
					}
				}
				break;
			case 3:
				LanguageWindow(WiiSettings.subtitleLanguage);
				break;
			case 4:
				CodepageWindow();
				break;
			case 5:
				if(strcmp(WiiSettings.subtitleColor, "FFFFFF00") == 0) // white
					sprintf(WiiSettings.subtitleColor, "00000000"); // black
				else if(strcmp(WiiSettings.subtitleColor, "00000000") == 0) // black
					sprintf(WiiSettings.subtitleColor, "FFFF0000"); // yellow
				else if(strcmp(WiiSettings.subtitleColor, "FFFF0000") == 0) // yellow
					sprintf(WiiSettings.subtitleColor, "FF000000"); // red
				else
					sprintf(WiiSettings.subtitleColor, "FFFFFF00"); // white
				break;
			case 6:
				WiiSettings.subtitleSize += 0.5;
				if(WiiSettings.subtitleSize > 5)
					WiiSettings.subtitleSize = 1;
				break;
		}

		if(ret >= 0 || firstRun)
		{
			firstRun = false;

			sprintf(options.value[0], "%s", WiiSettings.subtitleVisibility ? "On" : "Off");
			sprintf(options.value[1], "%s", WiiSettings.monofont ? "On" : "Off");
			sprintf(options.value[2], "%.2f %s", WiiSettings.subtitleDelay, gettext("sec"));
			strcpy(options.value[3], languages[GetLangIndex(WiiSettings.subtitleLanguage)].language);
			if(GetCodepageIndex() == 0)
				sprintf(options.value[4], "Default");
			else
				sprintf(options.value[4], "%s (%s)", codepages[GetCodepageIndex()].cpname, codepages[GetCodepageIndex()].language);

			if(strcmp(WiiSettings.subtitleColor, "FFFFFF00") == 0)
				sprintf(options.value[5], "White");
			else if(strcmp(WiiSettings.subtitleColor, "00000000") == 0)
				sprintf(options.value[5], "Black");
			else if(strcmp(WiiSettings.subtitleColor, "FFFF0000") == 0)
				sprintf(options.value[5], "Yellow");
			else
				sprintf(options.value[5], "Red");

			sprintf(options.value[6], "%.1f", WiiSettings.subtitleSize);

			optionBrowser.TriggerUpdate();
		}

		if(backBtn.GetState() == STATE_CLICKED)
		{
			ChangeMenuNoHistory(MENU_SETTINGS);
		}
	}
	SuspendGui();
	mainWindow->Remove(&optionBrowser);
	mainWindow->Remove(&w);
	mainWindow->Remove(&titleTxt);
}

/****************************************************************************
 * MenuSettings
 ***************************************************************************/
static const char *GetConsoleTypeName()
{
	static vu16* const _vWii = (vu16*)0xCD8005A0;
	if(*_vWii == 0xCAFE)
		return "Wii U (vWii)";
	u32 mios_size = 0;
	if(ES_GetStoredTMDSize(0x0000000100000101ULL, &mios_size) == 0 && mios_size > 0)
		return "Wii (RVL-001)";
	return "Wii (RVL-101 / Mini)";
}

static void FormatSystemMenuVersion(char *out, size_t out_cap)
{
	u32 tmd_size = 0;
	if(ES_GetStoredTMDSize(0x0000000100000002ULL, &tmd_size) < 0 || tmd_size == 0 || tmd_size > 4096)
	{
		snprintf(out, out_cap, "Unknown");
		return;
	}
	static u8 tmd_buf[4096] ATTRIBUTE_ALIGN(32);
	if(ES_GetStoredTMD(0x0000000100000002ULL, (signed_blob *)tmd_buf, tmd_size) < 0)
	{
		snprintf(out, out_cap, "Unknown");
		return;
	}
	tmd *ptmd = (tmd *)SIGNATURE_PAYLOAD((signed_blob *)tmd_buf);
	u16 v = ptmd->title_version;
	const char *name = NULL;
	switch(v)
	{
		case 512: name = "4.3J"; break;
		case 513: name = "4.3U"; break;
		case 514: name = "4.3E"; break;
		case 518: name = "4.3K"; break;
		case 480: name = "4.2J"; break;
		case 481: name = "4.2U"; break;
		case 482: name = "4.2E"; break;
		case 486: name = "4.2K"; break;
		case 448: name = "4.1J"; break;
		case 449: name = "4.1U"; break;
		case 450: name = "4.1E"; break;
		case 454: name = "4.1K"; break;
		case 416: name = "4.0J"; break;
		case 417: name = "4.0U"; break;
		case 418: name = "4.0E"; break;
		case 384: name = "3.4J"; break;
		case 385: name = "3.4U"; break;
		case 386: name = "3.4E"; break;
		case 352: name = "3.3J"; break;
		case 353: name = "3.3U"; break;
		case 354: name = "3.3E"; break;
		case 544: name = "4.3J (vWii)"; break;
		case 545: name = "4.3U (vWii)"; break;
		case 546: name = "4.3E (vWii)"; break;
		case 608: name = "4.3J (vWii)"; break;
		case 609: name = "4.3U (vWii)"; break;
		case 610: name = "4.3E (vWii)"; break;
		case 4609: name = "4.3U (Wii Mini)"; break;
		case 4610: name = "4.3E (Wii Mini)"; break;
	}
	if(name)
		snprintf(out, out_cap, "%s (v%u)", name, (unsigned)v);
	else
		snprintf(out, out_cap, "v%u", (unsigned)v);
}

static void MenuSettings()
{
	int ret;
	int i = 0;
	
	OptionList options;
	memset(&options, 0, sizeof(options));

	sprintf(options.name[i++], "Global");
	sprintf(options.name[i++], "Videos");
	sprintf(options.name[i++], "Music");
	sprintf(options.name[i++], "DVD");
	sprintf(options.name[i++], "Online Media");
	sprintf(options.name[i++], "Network");
	sprintf(options.name[i++], "Subtitles");
	sprintf(options.name[i++], "Version");
	sprintf(options.name[i++], "Check for Updates");
	sprintf(options.name[i++], "Wii Channel Forwarder");
	sprintf(options.name[i++], "Wii Tube 1.1 Hub");

	options.length = i;

	for(i=0; i < options.length; i++)
	{
		options.value[i][0] = 0;
		options.icon[i] = 0;
	}
	sprintf(options.value[7], "%s", APPVERSION);
	sprintf(options.value[8], "GitHub");
	sprintf(options.value[9], "Guide");
	sprintf(options.value[10], "Open");

	GuiText titleTxt("Settings", 24, (GXColor){255, 255, 255, 255});
	titleTxt.SetAlignment(ALIGN_LEFT, ALIGN_TOP);
	titleTxt.SetPosition(112, 92);
	GuiText forkTxt("Forked off of WiiMC", 13, (GXColor){160, 160, 160, 255});
	forkTxt.SetAlignment(ALIGN_LEFT, ALIGN_TOP);
	forkTxt.SetPosition(226, 99);

	GuiText backBtnTxt("Go back", 18, (GXColor){255, 255, 255, 255});
	backBtnTxt.SetAlignment(ALIGN_CENTRE, ALIGN_TOP);
	backBtnTxt.SetPosition(-6, 10);
	GuiImage backBtnImg(btnBottom);
	GuiImage backBtnImgOver(btnBottomOver);
	if(screenwidth > 640) {
		backBtnImg.SetScaleX(1.112f);
		backBtnImgOver.SetScaleX(1.112f);
	}
	GuiImage backBtnArrow(arrowRightSmall);
	backBtnArrow.SetAlignment(ALIGN_CENTRE, ALIGN_TOP);
	backBtnArrow.SetPosition(backBtnTxt.GetTextWidth()/2 + 6, 11);
	GuiButton backBtn(screenwidth, btnBottom->GetHeight());
	backBtn.SetAlignment(ALIGN_LEFT, ALIGN_BOTTOM);
	backBtn.SetPosition(0, 0);
	backBtn.SetLabel(&backBtnTxt);
	backBtn.SetImage(&backBtnImg);
	backBtn.SetImageOver(&backBtnImgOver);
	backBtn.SetIcon(&backBtnArrow);
	backBtn.SetTrigger(trigA);
	backBtn.SetTrigger(trigB);

	GuiOptionBrowser optionBrowser(screenwidth-68, 9, &options);
	optionBrowser.SetPosition(68, 122);
	optionBrowser.TriggerUpdate();

	SuspendGui();
	mainWindow->Append(&optionBrowser);
	mainWindow->Append(&backBtn);
	mainWindow->Append(&titleTxt);
	mainWindow->Append(&forkTxt);
	ResumeGui();

	while(menuCurrent == MENU_SETTINGS && !guiShutdown)
	{
		usleep(THREAD_SLEEP);

		ret = optionBrowser.GetClickedOption();

		switch (ret)
		{
			case 0:
				ChangeMenuNoHistory(MENU_SETTINGS_GLOBAL);
				break;
			case 1:
				ChangeMenuNoHistory(MENU_SETTINGS_VIDEOS);
				break;
			case 2:
				ChangeMenuNoHistory(MENU_SETTINGS_MUSIC);
				break;
			case 3:
				ChangeMenuNoHistory(MENU_SETTINGS_DVD);
				break;
			case 4:
				ChangeMenuNoHistory(MENU_SETTINGS_ONLINEMEDIA);
				break;
			case 5:
				ChangeMenuNoHistory(MENU_SETTINGS_NETWORK);
				break;
			case 6:
				ChangeMenuNoHistory(MENU_SETTINGS_SUBTITLES);
				break;
			case 7:
			{
				char smver[48] = {0};
				FormatSystemMenuVersion(smver, sizeof(smver));
				char info[320];
				snprintf(info, sizeof(info),
					"Wii Tube v%s\nConsole: %s\nSystem Menu: %s\nIOS: %d\nForked off of WiiMC",
					APPVERSION, GetConsoleTypeName(), smver, IOS_GetVersion());
				InfoPrompt("Version", info);
				break;
			}
			case 8:
			{
				if(!InitializeNetwork(false))
				{
					ErrorPrompt("Unable to initialize network!");
					break;
				}
				ShowAction("Checking GitHub for updates...");
				char latest[48] = {0}, dlUrl[512] = {0};
				bool hasUpd = false;
				bool ok = YouTubeCheckUpdate(APPVERSION, latest, sizeof(latest), dlUrl, sizeof(dlUrl), &hasUpd);
				CancelAction();
				if(!ok)
				{
					ErrorPrompt("Could not reach GitHub Releases.");
				}
				else if(hasUpd)
				{
					char umsg[256];
					snprintf(umsg, sizeof(umsg), "Update available!\nCurrent: v%s\nLatest: v%s\nDownload and install now?", APPVERSION, latest);
					if(dlUrl[0] && WindowPrompt("Update Available", umsg, "Download", "Cancel") == 1)
					{
						char uerr[128] = {0};
						if(YouTubeDownloadUpdate(dlUrl, uerr, sizeof(uerr)))
							InfoPrompt("Update Installed", "Update complete! Restart Wii Tube from Homebrew Channel.");
						else
							ErrorPrompt(uerr[0] ? uerr : "Update download failed.");
					}
				}
				else
				{
					char umsg[200];
					snprintf(umsg, sizeof(umsg), "Current: v%s\nLatest GitHub tag: v%s", APPVERSION, latest);
					int uact = WindowPrompt("Reinstall / Select Version", umsg, "Reinstall Latest", "Select Version");
					if(uact == 1 && dlUrl[0])
					{
						char uerr[128] = {0};
						if(YouTubeDownloadUpdate(dlUrl, uerr, sizeof(uerr)))
							InfoPrompt("Update Installed", "Installed latest release! Restart Wii Tube from Homebrew Channel.");
						else
							ErrorPrompt(uerr[0] ? uerr : "Update download failed.");
					}
					else if(uact == 2)
					{
						ShowAction("Loading GitHub releases...");
						YTReleaseItem rels[8];
						int rcnt = YouTubeFetchRecentReleases(rels, 8);
						CancelAction();
						if(rcnt <= 0) { ErrorPrompt("Could not load releases from GitHub."); }
						else
						{
							GuiWindow rDlg(screenwidth, screenheight);
							GuiImage rDim(4, 4, (GXColor){0, 0, 0, 210});
							rDim.SetScaleX((float)screenwidth / 4.0f); rDim.SetScaleY((float)screenheight / 4.0f);
							rDlg.Append(&rDim);
							GuiImage rPan(4, 4, (GXColor){22, 24, 28, 255});
							rPan.SetScaleX(420.0f / 4.0f); rPan.SetScaleY(380.0f / 4.0f);
							rPan.SetAlignment(ALIGN_CENTRE, ALIGN_MIDDLE);
							rDlg.Append(&rPan);
							GuiText rHdr("Select Version", 20, (GXColor){255, 255, 255, 255});
							rHdr.SetAlignment(ALIGN_CENTRE, ALIGN_MIDDLE); rHdr.SetPosition(0, -162);
							rDlg.Append(&rHdr);
							GuiButton *rBtn[8] = {NULL}; GuiImage *rBg[8] = {NULL}; GuiImage *rBgO[8] = {NULL}; GuiText *rTxt[8] = {NULL};
							for(int ri = 0; ri < rcnt && ri < 8; ri++)
							{
								rBg[ri] = new GuiImage(4, 4, (GXColor){38, 42, 52, 255});
								rBg[ri]->SetScaleX(360.0f / 4.0f); rBg[ri]->SetScaleY(32.0f / 4.0f);
								rBgO[ri] = new GuiImage(4, 4, (GXColor){70, 78, 96, 255});
								rBgO[ri]->SetScaleX(360.0f / 4.0f); rBgO[ri]->SetScaleY(32.0f / 4.0f);
								char rlbl[64];
								snprintf(rlbl, sizeof(rlbl), "%s%s", rels[ri].tag, rels[ri].isLatest ? "  (Latest)" : "");
								rTxt[ri] = new GuiText(rlbl, 15, (GXColor){255, 255, 255, 255});
								rBtn[ri] = new GuiButton(360, 32);
								rBtn[ri]->SetAlignment(ALIGN_CENTRE, ALIGN_MIDDLE);
								rBtn[ri]->SetPosition(0, -118 + ri * 38);
								rBtn[ri]->SetImage(rBg[ri]); rBtn[ri]->SetImageOver(rBgO[ri]); rBtn[ri]->SetLabel(rTxt[ri]);
								rBtn[ri]->SetTrigger(trigA);
								rDlg.Append(rBtn[ri]);
							}
							SuspendGui(); mainWindow->Append(&rDlg); ResumeGui();
							int rpick = -1; bool rdone = false;
							while(!rdone && !ExitRequested)
							{
								usleep(THREAD_SLEEP);
								for(int ri = 0; ri < rcnt && ri < 8; ri++)
									if(rBtn[ri] && rBtn[ri]->GetState() == STATE_CLICKED) { rpick = ri; rdone = true; break; }
								for(int wp = 0; wp < 4; wp++) {
									u32 wd = userInput[wp].wpad ? userInput[wp].wpad->btns_d : 0;
									u16 pd = userInput[wp].pad.btns_d;
									if((wd & (WPAD_BUTTON_B | WPAD_BUTTON_HOME)) || (pd & PAD_BUTTON_B)) { rdone = true; break; }
								}
							}
							SuspendGui(); mainWindow->Remove(&rDlg); ResumeGui();
							for(int ri = 0; ri < 8; ri++) {
								if(rBtn[ri]) delete rBtn[ri]; if(rBg[ri]) delete rBg[ri];
								if(rBgO[ri]) delete rBgO[ri]; if(rTxt[ri]) delete rTxt[ri];
							}
							if(rpick >= 0 && rpick < rcnt)
							{
								char uerr[128] = {0};
								if(YouTubeDownloadUpdate(rels[rpick].dlUrl, uerr, sizeof(uerr)))
								{
									char okm[128];
									snprintf(okm, sizeof(okm), "Installed %s! Restart Wii Tube from Homebrew Channel.", rels[rpick].tag);
									InfoPrompt("Update Installed", okm);
								}
								else ErrorPrompt(uerr[0] ? uerr : "Update download failed.");
							}
						}
					}
				}
				break;
			}
			case 9:
			{
				InfoPrompt("Wii Channel Forwarder",
					"Wii Tube does not auto-flash WADs directly to NAND to avoid banner-brick risk.\n"
					"To add a Wii Menu forwarder safely: make a BootMii + Priiloader backup, "
					"create a forwarder pointing to /apps/wiitube/boot.dol (e.g. WiiGSC/ModMii), "
					"and install it with YAWM ModMii Edition.");
				break;
			}
			case 10:
				ShowWiiTubeHubDialog();
				break;
		}

		if(backBtn.GetState() == STATE_CLICKED)
			ChangeMenu(menuPrevious);
	}
	SuspendGui();
	mainWindow->Remove(&optionBrowser);
	mainWindow->Remove(&backBtn);
	mainWindow->Remove(&forkTxt);
	mainWindow->Remove(&titleTxt);
}
extern unsigned guiDelay;

static void VideoProgressCallback(void *ptr)
{
	GuiButton *b = (GuiButton *)ptr;

	double total = wiiGetTimeLength();
	double done = wiiGetTimePos();
	double percent = 0;
	double percent_2 = 0; // This fixes the seekbar delay when tiled rendering.
	
	if(total > 0)
		percent = done/total;
	
	if(b->GetState() == STATE_CLICKED)
	{
		if(b->GetStateChan() >= 0)
		{
			guiDelay = 4;
			percent_2 = (userInput[b->GetStateChan()].wpad->ir.x - b->GetLeft())/560.0;
			if(percent_2 > 1.0) percent_2 = 1.0;
			else if(percent_2 < 0) percent_2 = 0;
			done = total*percent_2;
			ShutoffRumble();
			wiiSeekPos((int)done);
		}
		b->ResetState();
	}
	
	if(percent <= 0.02)
	{
		videobarProgressLeftImg->SetVisible(false);
		videobarProgressMidImg->SetTile(0);
		videobarProgressLineImg->SetVisible(false);
		videobarProgressRightImg->SetVisible(false);
	}
	else if(percent >= 0.99)
	{
		videobarProgressLeftImg->SetVisible(true);
		videobarProgressMidImg->SetTile(136);
		videobarProgressLineImg->SetVisible(false);
		videobarProgressRightImg->SetVisible(true);
	}
	else
	{
		int tile = 136*percent;
		videobarProgressLeftImg->SetVisible(true);
		videobarProgressMidImg->SetTile(tile);
		videobarProgressLineImg->SetPosition(8 + tile*4, 60);
		videobarProgressLineImg->SetVisible(true);
		videobarProgressRightImg->SetVisible(false);
	}
	char time[50] = { 0 };
	char frames[32] = { 0 };
	char mem[32] = { 0 };
	char fps[32] = { 0 };
	wiiGetTimeDisplay(time);
	wiiGetDroppedFrames(frames);
	wiiGetMemory(mem);
	wiiGetFPS(fps);

	if(time[0] == 0)
		videobarTime->SetText(NULL);
	else
		videobarTime->SetText(time);

	if(WiiSettings.debug == 2)
		videobarDropped->SetText(frames);
	else if (WiiSettings.debug == 3) {
		videobarDropped->SetText(frames);
		videobarMemory->SetText(mem);
	} else if (WiiSettings.debug == 4) {
		videobarDropped->SetText(frames);
		videobarMemory->SetText(mem);
		videobarFPS->SetText(fps);  // Also includes width/height/samplerate/channels
	}
}

static void VideoVolumeLevelCallback(void *ptr)
{
	GuiButton *b = (GuiButton *)ptr;

	if(b->GetState() == STATE_CLICKED)
	{
		if(b->GetStateChan() >= 0)
		{
			WiiSettings.volume = 100 - 100*((userInput[b->GetStateChan()].wpad->ir.y-5 - b->GetTop())/140.0);

			if(WiiSettings.volume > 94)
				WiiSettings.volume = 100;
			else if(WiiSettings.volume < 8)
				WiiSettings.volume = 0;

			wiiSetVolume(WiiSettings.volume);
		}
		b->ResetState();
	}

	float percent = WiiSettings.volume/100.0;
	int tile = 32*percent;

	if(percent < 0.05)
	{
		videobarVolumeLevelBottomImg->SetVisible(false);
		videobarVolumeLevelLineImg->SetVisible(false);
		videobarVolumeLevelTopImg->SetVisible(false);
	}
	else if(percent > 0.95)
	{
		videobarVolumeLevelBottomImg->SetVisible(true);
		videobarVolumeLevelLineImg->SetVisible(false);
		videobarVolumeLevelTopImg->SetVisible(true);
		tile = 32;
	}
	else
	{
		videobarVolumeLevelBottomImg->SetVisible(true);
		videobarVolumeLevelLineImg->SetPosition(20, -90-tile*4);
		videobarVolumeLevelLineImg->SetVisible(true);
		videobarVolumeLevelTopImg->SetVisible(false);
	}
	videobarVolumeLevelMidImg->SetTileVertical(tile);
	videobarVolumeLevelMidImg->SetPosition(20, -90-tile*4);
}

bool VideoVolumeLevelBarVisible()
{
	return videobarVolumeLevelBtn->IsVisible();
}

void ShowVideoVolumeLevelBar()
{
	videobarVolumeLevelBtn->SetVisible(true);
	videobarVolumeLevelBtn->SetState(STATE_DEFAULT);
}

void HideVideoVolumeLevelBar()
{
	videobarVolumeLevelBtn->SetVisible(false);
	videobarVolumeLevelBtn->SetState(STATE_DISABLED);
	videobarVolumeLevelTopImg->SetVisible(false);
	videobarVolumeLevelMidImg->SetTileVertical(0);
	videobarVolumeLevelLineImg->SetVisible(false);
	videobarVolumeLevelBottomImg->SetVisible(false);
}

static void VideoVolumeCallback(void *ptr)
{
	GuiButton *b = (GuiButton *)ptr;
	if(b->GetState() == STATE_CLICKED)
	{
		b->ResetState();

		// show/hide volume level bar
		if(videobarVolumeLevelBtn->IsVisible())
			HideVideoVolumeLevelBar();
		else
			ShowVideoVolumeLevelBar();
	}
}

static void VideoBackwardCallback(void *ptr)
{
	GuiButton *b = (GuiButton *)ptr;
	if(b->GetState() == STATE_CLICKED)
	{
		b->ResetState();
		ShutoffRumble();
		wiiRewind();
	}
}

static void VideoPauseCallback(void *ptr)
{
	GuiButton *b = (GuiButton *)ptr;
	if(b->GetState() == STATE_CLICKED)
	{
		b->ResetState();
		ShutoffRumble();
		wiiPause();
	}
}

static void VideoForwardCallback(void *ptr)
{
	GuiButton *b = (GuiButton *)ptr;
	if(b->GetState() == STATE_CLICKED)
	{
		b->ResetState();
		ShutoffRumble();
		wiiFastForward();
	}
}

static void VideoMoreCallback(void *ptr)
{
	GuiButton *b = (GuiButton *)ptr;
	if(b->GetState() == STATE_CLICKED)
	{
		b->ResetState();
		ShutoffRumble();
		g_videoMoreRequested = true;
	}
}

static void AudioProgressCallback(void *ptr)
{
	GuiButton *b = (GuiButton *)ptr;

	double total = wiiGetTimeLength();
	double done = wiiGetTimePos();
	double percent = 0;
	double percent_2 = 0;

	if(!wiiAudioOnly())
		total = 0; // values are from a loaded video - do not show!

	if(total > 0)
		percent = done/total;

	if(b->GetState() == STATE_CLICKED)
	{
		if(b->GetStateChan() >= 0)
		{
/*			percent = (userInput[b->GetStateChan()].wpad->ir.x - b->GetLeft())/360.0;
			if(percent > 1.0) percent = 1.0;
			else if(percent < 0) percent = 0;
			done = total*percent;
			wiiSeekPos((int)done);*/

			// Figure out why above is glitchin'
			// the idea of percent_2 is to skip the progress bar
			// stuff from below and go directly to showing the current position.
			percent_2 = (userInput[b->GetStateChan()].wpad->ir.x - b->GetLeft())/360.0;
			if(percent_2 > 1.0) percent_2 = 1.0;
			else if(percent_2 < 0) percent_2 = 0;
			done = total*percent_2;
			wiiSeekPos((int)done);
		}
		b->ResetState();
	}

	if(percent <= 0.01)
	{
		audiobarProgressLeftImg->SetVisible(false);
		audiobarProgressMidImg->SetTile(0);
		audiobarProgressLineImg->SetVisible(false);
		audiobarProgressRightImg->SetVisible(false);
	}
	else if(percent <= 0.03)
	{
		audiobarProgressLeftImg->SetVisible(true);
		audiobarProgressMidImg->SetTile(0);
		audiobarProgressLineImg->SetPosition(8, 60);
		audiobarProgressLineImg->SetVisible(true);
		audiobarProgressRightImg->SetVisible(false);
	}
	else if(percent >= 0.98)
	{
		audiobarProgressLeftImg->SetVisible(true);
		audiobarProgressMidImg->SetTile(86);
		audiobarProgressLineImg->SetVisible(false);
		audiobarProgressRightImg->SetVisible(true);
	}
	else
	{
		audiobarProgressLeftImg->SetVisible(true);
		int tile = 86*percent;
		audiobarProgressMidImg->SetTile(tile);
		audiobarProgressLineImg->SetPosition(8 + tile*4, 60);
		audiobarProgressLineImg->SetVisible(true);
		audiobarProgressRightImg->SetVisible(false);
	}
}

static void AudioVolumeLevelCallback(void *ptr)
{
	GuiButton *b = (GuiButton *)ptr;

	if(b->GetState() == STATE_CLICKED)
	{
		if(b->GetStateChan() >= 0)
		{
			WiiSettings.volume = 100 - 100*((userInput[b->GetStateChan()].wpad->ir.y-5 - b->GetTop())/140.0);

			if(WiiSettings.volume > 94)
				WiiSettings.volume = 100;
			else if(WiiSettings.volume < 8)
				WiiSettings.volume = 0;

			wiiSetVolume(WiiSettings.volume);
		}
		b->ResetState();
	}

	float percent = WiiSettings.volume/100.0;
	int tile = 32*percent;

	if(percent < 0.05)
	{
		audiobarVolumeLevelBottomImg->SetVisible(false);
		audiobarVolumeLevelLineImg->SetVisible(false);
		audiobarVolumeLevelTopImg->SetVisible(false);
	}
	else if(percent > 0.95)
	{
		audiobarVolumeLevelBottomImg->SetVisible(true);
		audiobarVolumeLevelLineImg->SetVisible(false);
		audiobarVolumeLevelTopImg->SetVisible(true);
		tile = 32;
	}
	else
	{
		audiobarVolumeLevelBottomImg->SetVisible(true);
		audiobarVolumeLevelLineImg->SetPosition(320, -90-tile*4);
		audiobarVolumeLevelLineImg->SetVisible(true);
		audiobarVolumeLevelTopImg->SetVisible(false);
	}
	audiobarVolumeLevelMidImg->SetTileVertical(tile);
	audiobarVolumeLevelMidImg->SetPosition(320, -90-tile*4);
}

static void ShowAudioVolumeLevelBar()
{
	audiobarVolumeLevelBtn->SetVisible(true);
	audiobarVolumeLevelBtn->SetState(STATE_DEFAULT);
}

static void HideAudioVolumeLevelBar()
{
	audiobarVolumeLevelBtn->SetVisible(false);
	audiobarVolumeLevelBtn->SetState(STATE_DISABLED);
	audiobarVolumeLevelTopImg->SetVisible(false);
	audiobarVolumeLevelMidImg->SetTileVertical(0);
	audiobarVolumeLevelLineImg->SetVisible(false);
	audiobarVolumeLevelBottomImg->SetVisible(false);
}

static void AudioVolumeCallback(void *ptr)
{
	GuiButton *b = (GuiButton *)ptr;
	if(b->GetState() == STATE_CLICKED)
	{
		b->ResetState();

		// show/hide volume level bar
		if(audiobarVolumeLevelBtn->IsVisible())
			HideAudioVolumeLevelBar();
		else
			ShowAudioVolumeLevelBar();
	}
}

//int debug_space = 0;

static void AudioNowPlayingCallback(void *ptr)
{
	if(nowPlayingSet)
		return;

	if(!wiiAudioOnly())
	{
		if(audiobarNowPlayingBtn->IsVisible())
			audiobarNowPlayingBtn->SetVisible(false);
		return;
	}
	else
	{
		if((!audiobarNowPlayingBtn->IsVisible() && WiiSettings.screensaverArt >= ART_FULL && !screensaverThreadHalt) ||
				menuCurrent == MENU_BROWSE_VIDEOS)
			audiobarNowPlayingBtn->SetVisible(false);
		else
			audiobarNowPlayingBtn->SetVisible(true);
	}

	double total = wiiGetTimeLength();

	
/*	ShowAreaInfo(MEM2_OTHER); // Check gui and other
							char debug_txtmem[32];
							sprintf(debug_txtmem, "m1(%.4f) m2(%.4f) oth(%d)",
							((float)((char*)SYS_GetArena1Hi()-(char*)SYS_GetArena1Lo()))/0x100000,
							((float)((char*)SYS_GetArena2Hi()-(char*)SYS_GetArena2Lo()))/0x100000, debug_space);
							audiobarNowPlaying[0]->SetText(debug_txtmem);
	*/
	if(embedded_pic)
		thumbLoad = true;
	
	// Update art after 8 secs
	if(artTimer == 0)
		artTimer = gettime();
	//if((isTunein || isYggdrasil || isAnisonFM || isCVGM) && diff_sec(artTimer, gettime()) > (u32) 8) {
	if(diff_sec(artTimer, gettime()) > (u32) 8) {
		//BROWSERENTRY *loadIndex = thumbIndex;
		//streamtitle_changed = 1;
		if(isTunein || isYggdrasil || isAnisonFM || isCVGM) {
			isUpdateArt = true;
			//artTimer = 0;
		//} else if(browser.selIndex->icon == ICON_PLAY && browser.selIndex->image != NULL) {
		} else if(strstr(browser.selIndex->file, loadedFile) != NULL && browser.selIndex->image != NULL) {
			//streamtitle_changed = 1;
			//++thishow;
			//printf("how many: %d", thishow);
			
			if(WiiSettings.artwork && streamname[0] == 0x59 && streamname[1] == 0x67) // Yg
						isYggdrasil = true;
					else
						isYggdrasil = false;
					if(WiiSettings.artwork && browser.selIndex->tunein != NULL)
						isTunein = true;
					else
						isTunein = false;
					if(WiiSettings.artwork && streamname[0] == 0x41 && streamname[1] == 0x4E) // AN
						isAnisonFM = true;
					else
						isAnisonFM = false;
					if(WiiSettings.artwork && streamname[0] == 0x43 && streamname[1] == 0x56) // CV
						isCVGM = true;
					else
						isCVGM = false;
					
					// Starting point
					if(isTunein || isAnisonFM || isYggdrasil || isCVGM) {
					//	isUpdateArt = true;
					//	update_art = true;
						if(artSettingsChanged || (isYggdrasil && yggNoUpdate)) // for transactionid
							isUpdateArt = true;
						else
							update_art = true;
						artSettingsChanged = false;
					}
		}
		//if(strncmp(loadedFile, "http:", 5) == 0) //use to limit
		artTimer = 0;
	}

	// display ICY data
	if(total <= 0.01)
	{
		if(strncmp(loadedFile, "http:", 5) == 0)
		{
			if(streamtitle_changed)
			{
				//ShowAreaInfo(MEM2_OTHER);
				//ShowAreaInfo(MEM2_GUI);
				//char debug_txtmem[32];
				//sprintf(debug_txtmem, "%d", debug_space);
				//audiobarNowPlaying[0]->SetText(debug_txtmem);

				if(streamtitle[0] != 0)
				{
					artTimer = 0;
					// Avoid showing art on other (not playing) entries.
					if(strstr(browser.selIndex->file, loadedFile) != NULL && browser.selIndex->image != NULL) {
					
					if(WiiSettings.artwork && streamname[0] == 0x59 && streamname[1] == 0x67) // Yg
						isYggdrasil = true;
					else
						isYggdrasil = false;
					if(WiiSettings.artwork && browser.selIndex->tunein != NULL)
						isTunein = true;
					else
						isTunein = false;
					if(WiiSettings.artwork && streamname[0] == 0x41 && streamname[1] == 0x4E) // AN
						isAnisonFM = true;
					else
						isAnisonFM = false;
					if(WiiSettings.artwork && streamname[0] == 0x43 && streamname[1] == 0x56) // CV
						isCVGM = true;
					else
						isCVGM = false;
					
					// Starting point
					if(isTunein || isAnisonFM || isYggdrasil || isCVGM)
						isUpdateArt = true;
					}
					
					char *dash = strchr(streamtitle,'-');  
					if(dash != NULL)
					{
						char artist[128];
						snprintf(artist, dash-streamtitle+1, "%s", streamtitle);
						audiobarNowPlaying[1]->SetText(artist);
						++dash;
						while(dash[0] == ' ') ++dash;
						if(strlen(dash) == 0) dash = NULL;
						audiobarNowPlaying[2]->SetText(dash);
					}
					else
					{
						audiobarNowPlaying[1]->SetText(streamtitle);
						audiobarNowPlaying[2]->SetText(NULL);
					}
				}
				else
				{
					audiobarNowPlaying[1]->SetText("Internet Stream");
					audiobarNowPlaying[2]->SetText(NULL);
				}
				streamtitle_changed = 0;
			}
			if(streamname_changed)
			{
				if(streamname[0] != 0)
					audiobarNowPlaying[3]->SetText(streamname);
				else
					audiobarNowPlaying[3]->SetText(NULL);
				
				streamname_changed = 0;
			}
		}
		return;
	}

	if(!nowPlayingSet && total > 0)
	{
		nowPlayingSet = true;
		char *title = NULL;
		char *artist = NULL;
		char *album = NULL;
		char *year = NULL;
		int i;

		audiobarNowPlaying[2]->SetText(NULL);
		audiobarNowPlaying[3]->SetText(NULL);

		title=wiiGetMetaTitle();
		if(title != NULL)
		{
			for(i=strlen(title)-1; i >= 0; i--)	if(title[i] == ' ') title[i] = '\0'; else break;

			if(strlen(title) > 0)
				audiobarNowPlaying[1]->SetText(title);
			
			/*if(strlen(title) > 0)
				adjustSS = strlen(title);
			else
				adjustSS = 0;*/
		}
		if(!title || title[0] == 0)
		{
			char tmp[MAXJOLIET+1];
			char *start = strrchr(loadedFile,'/');
			if(start != NULL) // start up starting part of path
				snprintf(tmp, MAXJOLIET, "%s", &start[1]);
			else
				snprintf(tmp, MAXJOLIET, "%s", loadedFile);
			StripExt(tmp);
			audiobarNowPlaying[1]->SetText(tmp);
		}

		artist = wiiGetMetaArtist();
		if(artist != NULL)
		{
			for(i=strlen(artist)-1; i >= 0; i--) if(artist[i] == ' ') artist[i] = '\0'; else break;
			
			if(strlen(artist) > 0)
				audiobarNowPlaying[2]->SetText(artist);
			
			//show mem
		/*	char debug_txtmem[64] = {0};
			sprintf(debug_txtmem, "m1(%.4f) m2(%.4f)",
			((float)((char*)SYS_GetArena1Hi()-(char*)SYS_GetArena1Lo()))/0x100000,
			((float)((char*)SYS_GetArena2Hi()-(char*)SYS_GetArena2Lo()))/0x100000);
			audiobarNowPlaying[2]->SetText(debug_txtmem); */
		}

		album = wiiGetMetaAlbum();
		if(album != NULL)
		{
			for(i=strlen(album)-1; i >= 0; i--) if(album[i] == ' ') album[i] = '\0'; else break;
		}

		year = wiiGetMetaYear();
		if(year != NULL)
		{
			for(i=strlen(year)-1; i >= 0; i--) if(year[i] == ' ') year[i] = '\0'; else break;
		}

		if(album && strlen(album) > 0 && year && strlen(year) > 0)
		{
			char *txt=(char*)mem2_malloc(sizeof(char)*1024, MEM2_GUI);

			if(txt)
			{
				sprintf(txt, "%s (%s)", album, year);
				audiobarNowPlaying[3]->SetText(txt);
				mem2_free(txt, MEM2_GUI);
			}
		}
		else if(album && strlen(album) > 0)
		{
			audiobarNowPlaying[3]->SetText(album);
		}
		else if(year && strlen(year) > 0)
		{
			audiobarNowPlaying[3]->SetText(year);
		}

		if(year) free(year);
		if(album) free(album);
		if(artist) free(artist);
		if(title) free(title);
	}
}

static void SetupGui()
{	
	static bool guiSetup = false;
	
	if(guiSetup)
		return;

	// pointers

	pointerImg[0] = player1_point_png;
	pointerImg[1] = player2_point_png;
	pointerImg[2] = player3_point_png;
	pointerImg[3] = player4_point_png;
	pointerGrabImg[0] = grab_png;
	pointerGrabImg[1] = grab_png;
	pointerGrabImg[2] = grab_png;
	pointerGrabImg[3] = grab_png;
	pointer[0] = new GuiImageData(pointerImg[0]);
	pointer[1] = new GuiImageData(pointerImg[1]);
	pointer[2] = new GuiImageData(pointerImg[2]);
	pointer[3] = new GuiImageData(pointerImg[3]);

	// triggers

	trigA = new GuiTrigger;
	trigA->SetSimpleTrigger(-1, WPAD_BUTTON_A | WPAD_CLASSIC_BUTTON_A, PAD_BUTTON_A, CTR_BUTTON_A);

	trigHeldA = new GuiTrigger;
	trigHeldA->SetHeldTrigger(-1, WPAD_BUTTON_A | WPAD_CLASSIC_BUTTON_A, PAD_BUTTON_A, CTR_BUTTON_A);

	trigB = new GuiTrigger;
	trigB->SetButtonOnlyTrigger(-1, WPAD_BUTTON_B | WPAD_CLASSIC_BUTTON_B, PAD_BUTTON_B, CTR_BUTTON_B);
	
	trigLeft = new GuiTrigger;
	trigLeft->SetButtonOnlyTrigger(-1, WPAD_BUTTON_LEFT | WPAD_CLASSIC_BUTTON_LEFT, PAD_BUTTON_LEFT, CTR_BUTTON_LEFT);
		
	trigRight = new GuiTrigger;
	trigRight->SetButtonOnlyTrigger(-1, WPAD_BUTTON_RIGHT | WPAD_CLASSIC_BUTTON_RIGHT, PAD_BUTTON_RIGHT, CTR_BUTTON_RIGHT);
	
	trigUp = new GuiTrigger;
	trigUp->SetButtonOnlyTrigger(-1, WPAD_BUTTON_UP | WPAD_CLASSIC_BUTTON_UP, PAD_BUTTON_UP, CTR_BUTTON_UP);

	trigDown = new GuiTrigger;
	trigDown->SetButtonOnlyTrigger(-1, WPAD_BUTTON_DOWN | WPAD_CLASSIC_BUTTON_DOWN, PAD_BUTTON_DOWN, CTR_BUTTON_DOWN);

	trigPlus = new GuiTrigger;
	trigPlus->SetButtonOnlyTrigger(-1, WPAD_BUTTON_PLUS | WPAD_CLASSIC_BUTTON_PLUS, PAD_BUTTON_Y, CTR_BUTTON_Y);

	trigMinus = new GuiTrigger;
	trigMinus->SetButtonOnlyTrigger(-1, WPAD_BUTTON_MINUS | WPAD_CLASSIC_BUTTON_MINUS, PAD_BUTTON_X, CTR_BUTTON_X);

	// images
	throbber = new GuiImageData(throbber_png);
	progressLeft = new GuiImageData(progressbar_left_png);
	progressMid = new GuiImageData(progressbar_mid_png);
	progressRight = new GuiImageData(progressbar_right_png);
	progressEmpty = new GuiImageData(progressbar_empty_png);
	progressShortEmpty = new GuiImageData(progressbar_short_empty_png);
	progressLongEmpty = new GuiImageData(progressbar_long_empty_png);
	progressLine = new GuiImageData(progressbar_line_png);
	volumeTop = new GuiImageData(volume_top_png);
	volumeMid = new GuiImageData(volume_mid_png);
	volumeBottom = new GuiImageData(volume_bottom_png);
	volumeEmpty = new GuiImageData(volume_empty_png);
	volumeLine = new GuiImageData(volume_line_png);
	
	bg = new GuiImageData(bg_jpg, GX_TF_RGBA8);
	bg->SetImage(bg_jpg, bg_jpg_size);
	navDivider = new GuiImageData(nav_divider_png);
	btnBottom = new GuiImageData(button_bottom_png);
	btnBottomOver = new GuiImageData(button_bottom_over_png);
	arrowRightSmall = new GuiImageData(arrow_right_small_png);
	
	// When using 854x screenwidth, this becomes garbled.
	disabled = new GuiImage(768,screenheight,(GXColor){0, 0, 0, 100});
	if(screenwidth > 640)
		disabled->SetScaleX(1.112f);
	actionbarLeft = new GuiImageData(actionbar_left_png);	
	actionbarMid = new GuiImageData(actionbar_mid_png);
	actionbarRight = new GuiImageData(actionbar_right_png);
	actionbarBackward = new GuiImageData(actionbar_backward_png);
	actionbarPause = new GuiImageData(actionbar_pause_png);
	actionbarPlay = new GuiImageData(actionbar_play_png);
	actionbarForward = new GuiImageData(actionbar_forward_png);
	actionbarRotate = new  GuiImageData(actionbar_continuous_png);
	actionbarSingle = new GuiImageData(actionbar_single_png);
	actionbarContinuous = new GuiImageData(actionbar_continuous_png);
	actionbarShuffle = new GuiImageData(actionbar_shuffle_png);
	actionbarLoop = new GuiImageData(actionbar_loop_png);	
	actionbarClose = new GuiImageData(actionbar_close_png);
	actionbarPlaylist = new GuiImageData(actionbar_playlist_png);
	actionbarVolume = new GuiImageData(actionbar_volume_png);
	actionbarThrough = new GuiImageData(actionbar_through_png);

	// video bar

	videobarLeftImg = new GuiImage(actionbarLeft);
	videobarMidImg = new GuiImage(actionbarMid);
	videobarMidImg->SetPosition(40, 0);
	videobarMidImg->SetTile(24); // 20x24 = 480
	videobarRightImg = new GuiImage(actionbarRight);
	videobarRightImg->SetPosition(520, 0);

	videobarProgressImg = new GuiImage(progressLongEmpty);
	videobarProgressLeftImg = new GuiImage(progressLeft);
	videobarProgressLeftImg->SetPosition(0, 60);
	videobarProgressLeftImg->SetVisible(false);
	videobarProgressMidImg = new GuiImage(progressMid);
	videobarProgressMidImg->SetPosition(8, 60);
	videobarProgressMidImg->SetTile(0);
	videobarProgressLineImg = new GuiImage(progressLine);
	videobarProgressLineImg->SetPosition(8, 60);
	videobarProgressRightImg = new GuiImage(progressRight);
	videobarProgressRightImg->SetAlignment(ALIGN_RIGHT, ALIGN_TOP);
	videobarProgressRightImg->SetPosition(0, 60);
	videobarProgressRightImg->SetVisible(false);
	videobarVolumeImg = new GuiImage(actionbarVolume);
	videobarVolumeImg->SetAlignment(ALIGN_CENTRE, ALIGN_MIDDLE);
	videobarBackwardImg = new GuiImage(actionbarBackward);
	videobarBackwardImg->SetAlignment(ALIGN_CENTRE, ALIGN_MIDDLE);
	videobarPauseImg = new GuiImage(actionbarPause);
	videobarPauseImg->SetAlignment(ALIGN_CENTRE, ALIGN_MIDDLE);
	videobarForwardImg = new GuiImage(actionbarForward);
	videobarForwardImg->SetAlignment(ALIGN_CENTRE, ALIGN_MIDDLE);
	
	videobarVolumeLevelImg = new GuiImage(volumeEmpty);
	videobarVolumeLevelImg->SetAlignment(ALIGN_LEFT, ALIGN_MIDDLE);
	videobarVolumeLevelTopImg = new GuiImage(volumeTop);
	videobarVolumeLevelTopImg->SetAlignment(ALIGN_LEFT, ALIGN_BOTTOM);
	videobarVolumeLevelTopImg->SetPosition(20, -220);
	videobarVolumeLevelTopImg->SetVisible(false);
	videobarVolumeLevelMidImg = new GuiImage(volumeMid);
	videobarVolumeLevelMidImg->SetAlignment(ALIGN_LEFT, ALIGN_BOTTOM);
	videobarVolumeLevelMidImg->SetTileVertical(0);
	videobarVolumeLevelLineImg = new GuiImage(volumeLine);
	videobarVolumeLevelLineImg->SetAlignment(ALIGN_LEFT, ALIGN_BOTTOM);
	videobarVolumeLevelLineImg->SetPosition(20, 0);
	videobarVolumeLevelLineImg->SetVisible(false);
	videobarVolumeLevelBottomImg = new GuiImage(volumeBottom);
	videobarVolumeLevelBottomImg->SetAlignment(ALIGN_LEFT, ALIGN_BOTTOM);
	videobarVolumeLevelBottomImg->SetPosition(20, -90);
	videobarVolumeLevelBottomImg->SetVisible(false);
	
	videobarVolumeTip = new GuiTooltip("Volume");
	videobarBackwardTip = new GuiTooltip("Skip Backward");
	videobarPauseTip = new GuiTooltip("Pause");
	videobarForwardTip = new GuiTooltip("Skip Forward");
	
	videobarProgressBtn = new GuiButton(videobarProgressImg->GetWidth(), videobarProgressImg->GetHeight());
	videobarProgressBtn->SetImage(videobarProgressImg);
	videobarProgressBtn->SetPosition(0, 60);
	videobarProgressBtn->SetTrigger(trigA);
	videobarProgressBtn->SetSelectable(false);
	videobarProgressBtn->SetUpdateCallback(VideoProgressCallback);
	
	videobarVolumeLevelBtn = new GuiButton(videobarVolumeLevelImg->GetWidth(), videobarVolumeLevelImg->GetHeight());
	videobarVolumeLevelBtn->SetImage(videobarVolumeLevelImg);
	videobarVolumeLevelBtn->SetPosition(20, -90);
	videobarVolumeLevelBtn->SetAlignment(ALIGN_LEFT, ALIGN_BOTTOM);
	videobarVolumeLevelBtn->SetTrigger(trigA);
	videobarVolumeLevelBtn->SetSelectable(false);
	videobarVolumeLevelBtn->SetVisible(false);
	videobarVolumeLevelBtn->SetState(STATE_DISABLED);
	videobarVolumeLevelBtn->SetUpdateCallback(VideoVolumeLevelCallback);

	videobarVolumeBtn = new GuiButton(40, 40);
	videobarVolumeBtn->SetPosition(10, 4);
	videobarVolumeBtn->SetAlignment(ALIGN_LEFT, ALIGN_TOP);
	videobarVolumeBtn->SetImage(videobarVolumeImg);
	//videobarVolumeBtn->SetTooltip(videobarVolumeTip);
	videobarVolumeBtn->SetTrigger(trigA);
	videobarVolumeBtn->SetSelectable(false);
	videobarVolumeBtn->SetUpdateCallback(VideoVolumeCallback);
	videobarVolumeBtn->SetEffectGrow();

	videobarBackwardBtn = new GuiButton(40, 40);
	videobarBackwardBtn->SetPosition(-60, 4);
	videobarBackwardBtn->SetAlignment(ALIGN_CENTRE, ALIGN_TOP);
	videobarBackwardBtn->SetImage(videobarBackwardImg);
	//videobarBackwardBtn->SetTooltip(videobarBackwardTip);
	videobarBackwardBtn->SetTrigger(trigA);
	videobarBackwardBtn->SetSelectable(false);
	videobarBackwardBtn->SetUpdateCallback(VideoBackwardCallback);
	videobarBackwardBtn->SetEffectGrow();

	videobarPauseBtn = new GuiButton(40, 40);
	videobarPauseBtn->SetPosition(0, 4);
	videobarPauseBtn->SetAlignment(ALIGN_CENTRE, ALIGN_TOP);
	videobarPauseBtn->SetImage(videobarPauseImg);
	//videobarPauseBtn->SetTooltip(videobarPauseTip);
	videobarPauseBtn->SetTrigger(trigA);
	videobarPauseBtn->SetSelectable(false);
	videobarPauseBtn->SetUpdateCallback(VideoPauseCallback);
	videobarPauseBtn->SetEffectGrow();
	
	videobarForwardBtn = new GuiButton(40, 40);
	videobarForwardBtn->SetPosition(60, 4);
	videobarForwardBtn->SetAlignment(ALIGN_CENTRE, ALIGN_TOP);
	videobarForwardBtn->SetImage(videobarForwardImg);
	//videobarForwardBtn->SetTooltip(videobarForwardTip);
	videobarForwardBtn->SetTrigger(trigA);
	videobarForwardBtn->SetSelectable(false);
	videobarForwardBtn->SetUpdateCallback(VideoForwardCallback);
	videobarForwardBtn->SetEffectGrow();
	
	videobarTime = new GuiText(NULL, 16, (GXColor){255, 255, 255, 255});
	videobarTime->SetAlignment(ALIGN_RIGHT, ALIGN_TOP);
	videobarTime->SetPosition(-20, 14);
	
	videobarDropped = new GuiText(NULL, 16, (GXColor){255, 255, 255, 255});
	videobarDropped->SetAlignment(ALIGN_LEFT, ALIGN_TOP);
	videobarDropped->SetPosition(50, 12);
	
	videobarMemory = new GuiText(NULL, 14, (GXColor){255, 255, 255, 255});
	videobarMemory->SetAlignment(ALIGN_LEFT, ALIGN_TOP);
	videobarMemory->SetPosition(50, 0);
	
	videobarFPS = new GuiText(NULL, 14, (GXColor){255, 255, 255, 255});
	videobarFPS->SetAlignment(ALIGN_LEFT, ALIGN_TOP);
	videobarFPS->SetPosition(50, 28);

	videobar = new GuiWindow(560, 80);

	videobar->Append(videobarLeftImg);
	videobar->Append(videobarMidImg);
	videobar->Append(videobarRightImg);
	videobar->Append(videobarProgressBtn);
	videobar->Append(videobarProgressLeftImg);
	videobar->Append(videobarProgressMidImg);
	videobar->Append(videobarProgressLineImg);
	videobar->Append(videobarProgressRightImg);
	videobar->Append(videobarVolumeBtn);
	videobar->Append(videobarVolumeLevelBtn);
	videobar->Append(videobarVolumeLevelTopImg);
	videobar->Append(videobarVolumeLevelMidImg);
	videobar->Append(videobarVolumeLevelLineImg);
	videobar->Append(videobarVolumeLevelBottomImg);
	videobar->Append(videobarBackwardBtn);
	videobar->Append(videobarPauseBtn);
	videobar->Append(videobarForwardBtn);
	videobarMoreBg = new GuiImage(4, 4, (GXColor){48, 48, 54, 210});
	videobarMoreBg->SetScaleX(42.0f / 4.0f);
	videobarMoreBg->SetScaleY(34.0f / 4.0f);
	videobarMoreBgO = new GuiImage(4, 4, (GXColor){96, 100, 112, 240});
	videobarMoreBgO->SetScaleX(42.0f / 4.0f);
	videobarMoreBgO->SetScaleY(34.0f / 4.0f);
	videobarMoreTxt = new GuiText("...", 20, (GXColor){255, 255, 255, 255});
	videobarMoreBtn = new GuiButton(42, 34);
	videobarMoreBtn->SetAlignment(ALIGN_LEFT, ALIGN_TOP);
	videobarMoreBtn->SetPosition(58, 6);
	videobarMoreBtn->SetImage(videobarMoreBg);
	videobarMoreBtn->SetImageOver(videobarMoreBgO);
	videobarMoreBtn->SetLabel(videobarMoreTxt);
	videobarMoreBtn->SetTrigger(trigA);
	videobarMoreBtn->SetSelectable(false);
	videobarMoreBtn->SetUpdateCallback(VideoMoreCallback);
	videobarMoreBtn->SetEffectGrow();
	videobar->Append(videobarMoreBtn);
	videobar->Append(videobarTime);
	videobar->Append(videobarDropped);
	videobar->Append(videobarMemory);
	videobar->Append(videobarFPS);

	videobar->SetAlignment(ALIGN_CENTRE, ALIGN_BOTTOM);
	videobar->SetPosition(0, -30);
	
	// audio bar

	audiobarLeftImg = new GuiImage(actionbarLeft);
	audiobarMidImg = new GuiImage(actionbarMid);
	audiobarMidImg->SetPosition(40, 0);
	audiobarMidImg->SetTile(14); // 20x14 = 280
	audiobarRightImg = new GuiImage(actionbarRight);
	audiobarRightImg->SetPosition(320, 0);

	audiobarProgressImg = new GuiImage(progressEmpty);
	audiobarProgressLeftImg = new GuiImage(progressLeft);
	audiobarProgressLeftImg->SetPosition(0, 60);
	audiobarProgressLeftImg->SetVisible(false);
	audiobarProgressMidImg = new GuiImage(progressMid);
	audiobarProgressMidImg->SetPosition(8, 60);
	audiobarProgressMidImg->SetTile(0);
	audiobarProgressLineImg = new GuiImage(progressLine);
	audiobarProgressLineImg->SetPosition(12, 60);
	audiobarProgressLineImg->SetVisible(false);
	audiobarProgressRightImg = new GuiImage(progressRight);
	audiobarProgressRightImg->SetAlignment(ALIGN_RIGHT, ALIGN_TOP);
	audiobarProgressRightImg->SetPosition(0, 60);
	audiobarProgressRightImg->SetVisible(false);
	audiobarPlaylistImg = new GuiImage(actionbarPlaylist);
	audiobarPlaylistImg->SetAlignment(ALIGN_CENTRE, ALIGN_MIDDLE);
	audiobarBackwardImg = new GuiImage(actionbarBackward);
	audiobarBackwardImg->SetAlignment(ALIGN_CENTRE, ALIGN_MIDDLE);
	audiobarPauseImg = new GuiImage(actionbarPlay);
	audiobarPauseImg->SetAlignment(ALIGN_CENTRE, ALIGN_MIDDLE);
	audiobarForwardImg = new GuiImage(actionbarForward);
	audiobarForwardImg->SetAlignment(ALIGN_CENTRE, ALIGN_MIDDLE);
	audiobarModeImg = new GuiImage;
	audiobarModeImg->SetAlignment(ALIGN_CENTRE, ALIGN_MIDDLE);
	audiobarVolumeImg = new GuiImage(actionbarVolume);
	audiobarVolumeImg->SetAlignment(ALIGN_CENTRE, ALIGN_MIDDLE);
	audiobarVolumeLevelImg = new GuiImage(volumeEmpty);
	audiobarVolumeLevelImg->SetAlignment(ALIGN_LEFT, ALIGN_MIDDLE);
	audiobarVolumeLevelTopImg = new GuiImage(volumeTop);
	audiobarVolumeLevelTopImg->SetAlignment(ALIGN_LEFT, ALIGN_BOTTOM);
	audiobarVolumeLevelTopImg->SetPosition(320, -220);
	audiobarVolumeLevelTopImg->SetVisible(false);
	audiobarVolumeLevelMidImg = new GuiImage(volumeMid);
	audiobarVolumeLevelMidImg->SetAlignment(ALIGN_LEFT, ALIGN_BOTTOM);
	audiobarVolumeLevelMidImg->SetTileVertical(0);
	audiobarVolumeLevelLineImg = new GuiImage(volumeLine);
	audiobarVolumeLevelLineImg->SetAlignment(ALIGN_LEFT, ALIGN_BOTTOM);
	audiobarVolumeLevelLineImg->SetPosition(320, 0);
	audiobarVolumeLevelLineImg->SetVisible(false);
	audiobarVolumeLevelBottomImg = new GuiImage(volumeBottom);
	audiobarVolumeLevelBottomImg->SetAlignment(ALIGN_LEFT, ALIGN_BOTTOM);
	audiobarVolumeLevelBottomImg->SetPosition(320, -90);
	audiobarVolumeLevelBottomImg->SetVisible(false);

	audiobarPlaylistTip = new GuiTooltip("Playlist");
	audiobarBackwardTip = new GuiTooltip("Restart");
	audiobarPauseTip = new GuiTooltip("Play");
	audiobarForwardTip = new GuiTooltip("Next");
	audiobarModeTip = new GuiTooltip("Single Play");
	audiobarVolumeTip = new GuiTooltip("Volume");

	UpdateAudiobarModeBtn();

	audiobarProgressBtn = new GuiButton(audiobarProgressImg->GetWidth(), audiobarProgressImg->GetHeight());
	audiobarProgressBtn->SetImage(audiobarProgressImg);
	audiobarProgressBtn->SetPosition(0, 60);
	audiobarProgressBtn->SetTrigger(trigA);
	audiobarProgressBtn->SetSelectable(false);
	audiobarProgressBtn->SetState(STATE_DISABLED);
	audiobarProgressBtn->SetAlpha(128);
	audiobarProgressBtn->SetUpdateCallback(AudioProgressCallback);
	
	audiobarPlaylistBtn = new GuiButton(40, 40);
	audiobarPlaylistBtn->SetPosition(10, 4);
	audiobarPlaylistBtn->SetImage(audiobarPlaylistImg);
	audiobarPlaylistBtn->SetTooltip(audiobarPlaylistTip);
	audiobarPlaylistBtn->SetTrigger(trigA);
	audiobarPlaylistBtn->SetEffectGrow();

	audiobarBackwardBtn = new GuiButton(40, 40);
	audiobarBackwardBtn->SetPosition(70, 4);
	audiobarBackwardBtn->SetImage(audiobarBackwardImg);
	audiobarBackwardBtn->SetTooltip(audiobarBackwardTip);
	audiobarBackwardBtn->SetTrigger(trigA);
	audiobarBackwardBtn->SetEffectGrow();
	audiobarBackwardBtn->SetState(STATE_DISABLED);
	audiobarBackwardBtn->SetAlpha(128);

	audiobarPauseBtn = new GuiButton(40, 40);
	audiobarPauseBtn->SetPosition(130, 4);
	audiobarPauseBtn->SetImage(audiobarPauseImg);
	audiobarPauseBtn->SetTooltip(audiobarPauseTip);
	audiobarPauseTip->SetPosition(-1, 0);
	audiobarPauseBtn->SetTrigger(trigA);
	audiobarPauseBtn->SetEffectGrow();
	audiobarPauseBtn->SetState(STATE_DISABLED);
	audiobarPauseBtn->SetAlpha(128);

	audiobarForwardBtn = new GuiButton(40, 40);
	audiobarForwardBtn->SetPosition(190, 4);
	audiobarForwardBtn->SetImage(audiobarForwardImg);
	audiobarForwardBtn->SetTooltip(audiobarForwardTip);
	audiobarForwardTip->SetPosition(-1, 0);
	audiobarForwardBtn->SetTrigger(trigA);
	audiobarForwardBtn->SetEffectGrow();
	audiobarForwardBtn->SetState(STATE_DISABLED);
	audiobarForwardBtn->SetAlpha(128);

	audiobarModeBtn = new GuiButton(40, 40);
	audiobarModeBtn->SetPosition(250, 4);
	audiobarModeBtn->SetImage(audiobarModeImg);
	audiobarModeBtn->SetTooltip(audiobarModeTip);
	audiobarModeTip->SetPosition(-1, 0);
	audiobarModeBtn->SetTrigger(trigA);
	audiobarModeBtn->SetEffectGrow();
	
	audiobarVolumeLevelBtn = new GuiButton(audiobarVolumeLevelImg->GetWidth(), audiobarVolumeLevelImg->GetHeight());
	audiobarVolumeLevelBtn->SetImage(audiobarVolumeLevelImg);
	audiobarVolumeLevelBtn->SetPosition(320, -90);
	audiobarVolumeLevelBtn->SetAlignment(ALIGN_LEFT, ALIGN_BOTTOM);
	audiobarVolumeLevelBtn->SetTrigger(trigA);
	audiobarVolumeLevelBtn->SetSelectable(false);
	audiobarVolumeLevelBtn->SetVisible(false);
	audiobarVolumeLevelBtn->SetState(STATE_DISABLED);
	audiobarVolumeLevelBtn->SetUpdateCallback(AudioVolumeLevelCallback);

	audiobarVolumeBtn = new GuiButton(40, 40);
	audiobarVolumeBtn->SetPosition(310, 4);
	audiobarVolumeBtn->SetImage(audiobarVolumeImg);
	audiobarVolumeBtn->SetTooltip(audiobarVolumeTip);
	audiobarVolumeTip->SetPosition(-1, 0);
	audiobarVolumeBtn->SetTrigger(trigA);
	audiobarVolumeBtn->SetUpdateCallback(AudioVolumeCallback);
	audiobarVolumeBtn->SetEffectGrow();
	
	audiobarNowPlaying[0] = new GuiText("now playing", 16, (GXColor){160, 160, 160, 255});
	audiobarNowPlaying[0]->SetAlignment(ALIGN_LEFT, ALIGN_TOP);
	audiobarNowPlaying[0]->SetPosition(10, 0);
	
	for(int i=1; i < 4; i++)
	{
		audiobarNowPlaying[i] = new GuiText(NULL, 16, (GXColor){255, 255, 255, 255});
		audiobarNowPlaying[i]->SetAlignment(ALIGN_LEFT, ALIGN_TOP);
		audiobarNowPlaying[i]->SetPosition(10, 20*i);
		audiobarNowPlaying[i]->SetMaxWidth(screenwidth-460);
	}

	audiobarNowPlayingBtn = new GuiButton(screenwidth-460, 80);
	audiobarNowPlayingBtn->SetLabel(audiobarNowPlaying[0], 0);
	audiobarNowPlayingBtn->SetLabel(audiobarNowPlaying[1], 1);
	audiobarNowPlayingBtn->SetLabel(audiobarNowPlaying[2], 2);
	audiobarNowPlayingBtn->SetLabel(audiobarNowPlaying[3], 3);
	audiobarNowPlayingBtn->SetSelectable(false);
	audiobarNowPlayingBtn->SetClickable(false);
	audiobarNowPlayingBtn->SetUpdateCallback(AudioNowPlayingCallback);
	audiobarNowPlayingBtn->SetVisible(false);

	audiobar2 = new GuiWindow(360, 80);
	audiobar2->SetAlignment(ALIGN_RIGHT, ALIGN_TOP);

	audiobar2->Append(audiobarLeftImg);
	audiobar2->Append(audiobarMidImg);
	audiobar2->Append(audiobarRightImg);
	audiobar2->Append(audiobarProgressBtn);
	audiobar2->Append(audiobarProgressLeftImg);
	audiobar2->Append(audiobarProgressMidImg);
	audiobar2->Append(audiobarProgressLineImg);
	audiobar2->Append(audiobarProgressRightImg);
	audiobar2->Append(audiobarPlaylistBtn);
	audiobar2->Append(audiobarBackwardBtn);
	audiobar2->Append(audiobarPauseBtn);
	audiobar2->Append(audiobarForwardBtn);
	audiobar2->Append(audiobarModeBtn);
	audiobar2->Append(audiobarVolumeBtn);
	audiobar2->Append(audiobarVolumeLevelBtn);
	audiobar2->Append(audiobarVolumeLevelTopImg);
	audiobar2->Append(audiobarVolumeLevelMidImg);
	audiobar2->Append(audiobarVolumeLevelLineImg);
	audiobar2->Append(audiobarVolumeLevelBottomImg);

	audiobar = new GuiWindow(screenwidth-90, 80);
	audiobar->SetAlignment(ALIGN_CENTRE, ALIGN_BOTTOM);
	audiobar->SetPosition(0, -30);
	audiobar->Append(audiobar2);

	audiobar->Append(audiobarNowPlayingBtn);

	statusText = new GuiText(NULL, 24, (GXColor){255, 255, 255, 255});
	statusText->SetVisible(false);

	// setup menu window
	menuWindow = new GuiWindow(screenwidth, screenheight);

	videoImg = new GuiImage();
	videoImg->SetImage(videoScreenshot, vmode->fbWidth, vmode->viHeight);
	videoImg->SetScaleX(screenwidth/(float)vmode->fbWidth);
	videoImg->SetVisible(false);
	menuWindow->Append(videoImg);

	bgImg = new GuiImage(bg);
	bgImg->SetAlignment(ALIGN_LEFT, ALIGN_TOP);
	if(screenwidth > 640)
		bgImg->SetScaleX(1.112f);
	bgImg->SetAlpha(255);
	
	navDividerImg = new GuiImage (navDivider);
	navDividerImg->SetAlignment(ALIGN_LEFT, ALIGN_TOP);
	if(screenwidth > 640)
		navDividerImg->SetScaleX(1.112f);
	navDividerImg->SetPosition(0, 85);

	//for dolphin
	//sprintf(curTheme, "%s", "red");

	//For arg themes
	ChangeTheme();

	menuWindow->Append(bgImg);
	menuWindow->Append(navDividerImg);

	logoBtnTip = new GuiTooltip ("Credits");
	logo = new GuiImageData (logo_png);
	logoBtnImg = new GuiImage (logo);
	logoBtn = new GuiButton(logo->GetWidth(), logo->GetHeight());
	logoBtn->SetAlignment(ALIGN_LEFT, ALIGN_TOP);
	logoBtnImg->SetScale(90, 19);
	logoBtn->SetPosition(54, 32);
//	logoBtnTip->SetPosition(-8, -28);
	logoBtn->SetImage(logoBtnImg);
	logoBtn->SetTrigger(trigA);
	logoBtn->SetSelectable(false);
//	logoBtn->SetTooltip(logoBtnTip);
	logoBtn->SetUpdateCallback(DisplayCredits);
	menuWindow->Append(logoBtn);

	navHighlight = new GuiImageData (nav_highlight_png);
	videos = new GuiImageData (nav_videos_png);
	videosOver = new GuiImageData (nav_videos_over_png);
	videosOn = new GuiImageData (nav_videos_on_png);
	music = new GuiImageData (nav_music_png);
	musicOver = new GuiImageData (nav_music_over_png);
	musicOn = new GuiImageData (nav_music_on_png);
	dvd = new GuiImageData (nav_dvd_png);
	dvdOver = new GuiImageData (nav_dvd_over_png);
	dvdOn = new GuiImageData (nav_dvd_on_png);
	online = new GuiImageData (nav_onlinemedia_png);
	onlineOver = new GuiImageData (nav_onlinemedia_over_png);
	onlineOn = new GuiImageData (nav_onlinemedia_on_png);
	settings = new GuiImageData (nav_settings_png);
	settingsOver = new GuiImageData (nav_settings_over_png);
	settingsOn = new GuiImageData (nav_settings_on_png);

	videosBtnTip = new GuiTooltip ("Videos");
	videosBtnImg = new GuiImage(videos);
	videosBtnOnImg = new GuiImage(videosOn);
	videosBtnOverImg = new GuiImage (videosOver);
	videosBtnHighlightImg = new GuiImage (navHighlight);
	videosBtnHighlightImg->SetPosition(-18, 10);
	videosBtnHighlightImg->SetAlpha(180);
	videosBtn = new GuiButton(24, 24);
	videosBtn->SetAlignment(ALIGN_LEFT, ALIGN_TOP);
	videosBtnImg->SetScale(24, 24);
	videosBtnOnImg->SetScale(24, 24);
	videosBtnOverImg->SetScale(24, 24);
	videosBtn->SetPosition(182, 30);
	videosBtnTip->SetPosition(54, 12);
	videosBtn->SetTooltip(videosBtnTip);
	videosBtn->SetImage(videosBtnImg);
	videosBtn->SetImageOver(videosBtnOverImg);
	videosBtn->SetIconOver(videosBtnHighlightImg);
	videosBtn->SetTrigger(trigA);
	videosBtn->SetSelectable(false);
	videosBtn->SetEffectGrow();
	videosBtn->SetUpdateCallback(ChangeMenuVideos);

	musicBtnTip = new GuiTooltip ("Music");
	musicBtnImg = new GuiImage(music);
	musicBtnOnImg = new GuiImage(musicOn);
	musicBtnOverImg = new GuiImage (musicOver);
	musicBtnHighlightImg = new GuiImage (navHighlight);
	musicBtnHighlightImg->SetPosition(-18, 10);
	musicBtnHighlightImg->SetAlpha(180);
	musicBtn = new GuiButton(24, 24);
	musicBtn->SetAlignment(ALIGN_LEFT, ALIGN_TOP);
	musicBtnImg->SetScale(24, 24);
	musicBtnOnImg->SetScale(24, 24);
	musicBtnOverImg->SetScale(24, 24);
	musicBtn->SetPosition(210, 30);
	musicBtnTip->SetPosition(54, 12);
	musicBtn->SetTooltip(musicBtnTip);
	musicBtn->SetImage(musicBtnImg);
	musicBtn->SetImageOver(musicBtnOverImg);
	musicBtn->SetIconOver(musicBtnHighlightImg);
	musicBtn->SetTrigger(trigA);
	musicBtn->SetSelectable(false);
	musicBtn->SetEffectGrow();
	musicBtn->SetUpdateCallback(ChangeMenuMusic);

	dvdBtnTip = new GuiTooltip ("DVD");
	dvdBtnImg = new GuiImage(dvd);
	dvdBtnOnImg = new GuiImage(dvdOn);
	dvdBtnOverImg = new GuiImage (dvdOver);
	dvdBtnHighlightImg = new GuiImage (navHighlight);
	dvdBtnHighlightImg->SetPosition(-18, 10);
	dvdBtnHighlightImg->SetAlpha(180);
	dvdBtn = new GuiButton(24, 24);
	dvdBtn->SetAlignment(ALIGN_LEFT, ALIGN_TOP);
	dvdBtnImg->SetScale(24, 24);
	dvdBtnOnImg->SetScale(24, 24);
	dvdBtnOverImg->SetScale(24, 24);
	dvdBtn->SetPosition(238, 30);
	dvdBtnTip->SetPosition(54, 12);
	dvdBtn->SetTooltip(dvdBtnTip);
	dvdBtn->SetImage(dvdBtnImg);
	dvdBtn->SetImageOver(dvdBtnOverImg);
	dvdBtn->SetIconOver(dvdBtnHighlightImg);
	dvdBtn->SetTrigger(trigA);
	dvdBtn->SetSelectable(false);
	dvdBtn->SetEffectGrow();
	dvdBtn->SetUpdateCallback(ChangeMenuDVD);

	onlineBtnTip = new GuiTooltip ("Online Media");
	onlineBtnImg = new GuiImage(online);
	onlineBtnOnImg = new GuiImage(onlineOn);
	onlineBtnOverImg = new GuiImage (onlineOver);
	onlineBtnHighlightImg = new GuiImage (navHighlight);
	onlineBtnHighlightImg->SetPosition(-18, 10);
	onlineBtnHighlightImg->SetAlpha(180);
	onlineBtn = new GuiButton(24, 24);
	onlineBtn->SetAlignment(ALIGN_LEFT, ALIGN_TOP);
	onlineBtnImg->SetScale(24, 24);
	onlineBtnOnImg->SetScale(24, 24);
	onlineBtnOverImg->SetScale(24, 24);
	onlineBtn->SetPosition(154, 30);
	onlineBtnTip->SetPosition(54, 12);
	onlineBtn->SetTooltip(onlineBtnTip);
	onlineBtn->SetImage(onlineBtnImg);
	onlineBtn->SetImageOver(onlineBtnOverImg);
	onlineBtn->SetIconOver(onlineBtnHighlightImg);
	onlineBtn->SetTrigger(trigA);
	onlineBtn->SetSelectable(false);
	onlineBtn->SetEffectGrow();
	onlineBtn->SetUpdateCallback(ChangeMenuOnline);

	settingsBtnTip = new GuiTooltip ("Settings");
	settingsBtnImg = new GuiImage(settings);
	settingsBtnOnImg = new GuiImage(settingsOn);
	settingsBtnOverImg = new GuiImage (settingsOver);
	settingsBtnHighlightImg = new GuiImage (navHighlight);
	settingsBtnHighlightImg->SetPosition(-18, 10);
	settingsBtnHighlightImg->SetAlpha(180);
	settingsBtn = new GuiButton(24, 24);
	settingsBtn->SetAlignment(ALIGN_LEFT, ALIGN_TOP);
	settingsBtnImg->SetScale(24, 24);
	settingsBtnOnImg->SetScale(24, 24);
	settingsBtnOverImg->SetScale(24, 24);
	settingsBtn->SetPosition(266, 30);
	settingsBtnTip->SetPosition(54, 12);
	settingsBtn->SetImage(settingsBtnImg);
	settingsBtn->SetImageOver(settingsBtnOverImg);
	settingsBtn->SetIconOver(settingsBtnHighlightImg);
	settingsBtn->SetTooltip(settingsBtnTip);
	settingsBtn->SetTrigger(trigA);
	settingsBtn->SetSelectable(false);
	settingsBtn->SetEffectGrow();
	settingsBtn->SetUpdateCallback(ChangeMenuSettings);

	menuWindow->Append(videosBtn);
	menuWindow->Append(musicBtn);
	menuWindow->Append(dvdBtn);
	menuWindow->Append(onlineBtn);
	menuWindow->Append(settingsBtn);

	searchIcon = new GuiImageData(nav_search_png);
	searchIconOver = new GuiImageData(nav_search_over_png);
	searchIconOn = new GuiImageData(nav_search_on_png);
	searchBtnTip = new GuiTooltip("Search YouTube (- / Q)");
	searchBtnImg = new GuiImage(searchIcon);
	searchBtnImg->SetAlignment(ALIGN_CENTRE, ALIGN_MIDDLE);
	searchBtnOnImg = new GuiImage(searchIconOn);
	searchBtnOnImg->SetAlignment(ALIGN_CENTRE, ALIGN_MIDDLE);
	searchBtnOverImg = new GuiImage(searchIconOver);
	searchBtnOverImg->SetAlignment(ALIGN_CENTRE, ALIGN_MIDDLE);
	searchBtnHighlightImg = new GuiImage(navHighlight);
	searchBtnHighlightImg->SetPosition(-10, 10);
	searchBtnHighlightImg->SetAlpha(180);
	searchBtn = new GuiButton(56, 56);
	searchBtn->SetAlignment(ALIGN_LEFT, ALIGN_TOP);
	searchBtn->SetPosition(2, 10);
	searchBtnTip->SetPosition(58, 18);
	searchBtn->SetTooltip(searchBtnTip);
	searchBtn->SetImage(searchBtnImg);
	searchBtn->SetImageOver(searchBtnOverImg);
	searchBtn->SetIconOver(searchBtnHighlightImg);
	searchBtn->SetTrigger(trigA);
	searchBtn->SetSelectable(false);
	searchBtn->SetEffectGrow();
	searchBtn->SetUpdateCallback(TriggerYouTubeSearch);
	menuWindow->Append(searchBtn);

	tvIcon = new GuiImageData(nav_tv_png);
	tvIconOver = new GuiImageData(nav_tv_over_png);
	tvBtnTip = new GuiTooltip("Device Connect");
	tvBtnImg = new GuiImage(tvIcon);
	tvBtnOverImg = new GuiImage(tvIconOver);
	tvBtnImg->SetScale(34, 34);
	tvBtnOverImg->SetScale(34, 34);
	tvBtn = new GuiButton(34, 34);
	tvBtn->SetAlignment(ALIGN_CENTRE, ALIGN_TOP);
	tvBtn->SetPosition(0, 24);
	tvBtnTip->SetPosition(0, 42);
	tvBtn->SetTooltip(tvBtnTip);
	tvBtn->SetImage(tvBtnImg);
	tvBtn->SetImageOver(tvBtnOverImg);
	tvBtn->SetTrigger(trigA);
	tvBtn->SetSelectable(false);
	tvBtn->SetEffectGrow();
	tvBtn->SetUpdateCallback(TriggerDeviceConnectBtn);
	menuWindow->Append(tvBtn);

	// Left rail icon buttons: 46x40 full-width white highlight box with dark inverted icon inside
	railHomeData = new GuiImageData(icon_home_png);
	railHomeDarkData = new GuiImageData(icon_home_dark_png);
	railHomeImg = new GuiImage(railHomeData);
	railHomeImg->SetScale(34, 34);
	railHomeImg->SetPosition(13, 7);
	railHomeDarkImg = new GuiImage(railHomeDarkData);
	railHomeDarkImg->SetScale(34, 34);
	railHomeDarkImg->SetPosition(13, 7);
	railHomeOverBg = new GuiImage(4, 4, (GXColor){255, 255, 255, 255});
	railHomeOverBg->SetScaleX(60.0f / 4.0f);
	railHomeOverBg->SetScaleY(48.0f / 4.0f);
	railHomeTip = new GuiTooltip("Recommended");
	railHomeTip->SetPosition(62, 14);
	railHomeBtn = new GuiButton(60, 48);
	railHomeBtn->SetAlignment(ALIGN_LEFT, ALIGN_TOP);
	railHomeBtn->SetPosition(0, 98);
	railHomeBtn->SetIcon(railHomeImg);
	railHomeBtn->SetIconOver(railHomeDarkImg);
	railHomeBtn->SetImageOver(railHomeOverBg);
	railHomeBtn->SetTooltip(railHomeTip);
	railHomeBtn->SetTrigger(trigA);
	railHomeBtn->SetSelectable(false);
	railHomeBtn->SetUpdateCallback(TriggerRailHome);
	menuWindow->Append(railHomeBtn);

	railFireData = new GuiImageData(icon_trending_png);
	railFireDarkData = new GuiImageData(icon_trending_dark_png);
	railFireImg = new GuiImage(railFireData);
	railFireImg->SetScale(34, 34);
	railFireImg->SetPosition(13, 7);
	railFireDarkImg = new GuiImage(railFireDarkData);
	railFireDarkImg->SetScale(34, 34);
	railFireDarkImg->SetPosition(13, 7);
	railFireOverBg = new GuiImage(4, 4, (GXColor){255, 255, 255, 255});
	railFireOverBg->SetScaleX(60.0f / 4.0f);
	railFireOverBg->SetScaleY(48.0f / 4.0f);
	railFireTip = new GuiTooltip("Trending");
	railFireTip->SetPosition(62, 14);
	railFireBtn = new GuiButton(60, 48);
	railFireBtn->SetAlignment(ALIGN_LEFT, ALIGN_TOP);
	railFireBtn->SetPosition(0, 152);
	railFireBtn->SetIcon(railFireImg);
	railFireBtn->SetIconOver(railFireDarkImg);
	railFireBtn->SetImageOver(railFireOverBg);
	railFireBtn->SetTooltip(railFireTip);
	railFireBtn->SetTrigger(trigA);
	railFireBtn->SetSelectable(false);
	railFireBtn->SetUpdateCallback(TriggerRailFire);
	menuWindow->Append(railFireBtn);

	railShortsData = new GuiImageData(icon_shorts_png);
	railShortsDarkData = new GuiImageData(icon_shorts_dark_png);
	railShortsImg = new GuiImage(railShortsData);
	railShortsImg->SetScale(34, 34);
	railShortsImg->SetPosition(13, 7);
	railShortsDarkImg = new GuiImage(railShortsDarkData);
	railShortsDarkImg->SetScale(34, 34);
	railShortsDarkImg->SetPosition(13, 7);
	railShortsOverBg = new GuiImage(4, 4, (GXColor){255, 255, 255, 255});
	railShortsOverBg->SetScaleX(60.0f / 4.0f);
	railShortsOverBg->SetScaleY(48.0f / 4.0f);
	railShortsTip = new GuiTooltip("Shorts (+ / E)");
	railShortsTip->SetPosition(62, 14);
	railShortsBtn = new GuiButton(60, 48);
	railShortsBtn->SetAlignment(ALIGN_LEFT, ALIGN_TOP);
	railShortsBtn->SetPosition(0, 206);
	railShortsBtn->SetIcon(railShortsImg);
	railShortsBtn->SetIconOver(railShortsDarkImg);
	railShortsBtn->SetImageOver(railShortsOverBg);
	railShortsBtn->SetTooltip(railShortsTip);
	railShortsBtn->SetTrigger(trigA);
	railShortsBtn->SetSelectable(false);
	railShortsBtn->SetUpdateCallback(TriggerRailShorts);
	menuWindow->Append(railShortsBtn);

	railMusicData = new GuiImageData(icon_music_png);
	railMusicDarkData = new GuiImageData(icon_music_dark_png);
	railMusicImg = new GuiImage(railMusicData);
	railMusicImg->SetScale(34, 34);
	railMusicImg->SetPosition(13, 7);
	railMusicDarkImg = new GuiImage(railMusicDarkData);
	railMusicDarkImg->SetScale(34, 34);
	railMusicDarkImg->SetPosition(13, 7);
	railMusicOverBg = new GuiImage(4, 4, (GXColor){255, 255, 255, 255});
	railMusicOverBg->SetScaleX(60.0f / 4.0f);
	railMusicOverBg->SetScaleY(48.0f / 4.0f);
	railMusicTip = new GuiTooltip("Music");
	railMusicTip->SetPosition(62, 14);
	railMusicBtn = new GuiButton(60, 48);
	railMusicBtn->SetAlignment(ALIGN_LEFT, ALIGN_TOP);
	railMusicBtn->SetPosition(0, 260);
	railMusicBtn->SetIcon(railMusicImg);
	railMusicBtn->SetIconOver(railMusicDarkImg);
	railMusicBtn->SetImageOver(railMusicOverBg);
	railMusicBtn->SetTooltip(railMusicTip);
	railMusicBtn->SetTrigger(trigA);
	railMusicBtn->SetSelectable(false);
	railMusicBtn->SetUpdateCallback(TriggerRailMusic);
	menuWindow->Append(railMusicBtn);

	railGamingData = new GuiImageData(icon_gaming_png);
	railGamingDarkData = new GuiImageData(icon_gaming_dark_png);
	railGamingImg = new GuiImage(railGamingData);
	railGamingImg->SetScale(34, 34);
	railGamingImg->SetPosition(13, 7);
	railGamingDarkImg = new GuiImage(railGamingDarkData);
	railGamingDarkImg->SetScale(34, 34);
	railGamingDarkImg->SetPosition(13, 7);
	railGamingOverBg = new GuiImage(4, 4, (GXColor){255, 255, 255, 255});
	railGamingOverBg->SetScaleX(60.0f / 4.0f);
	railGamingOverBg->SetScaleY(48.0f / 4.0f);
	railGamingTip = new GuiTooltip("Gaming");
	railGamingTip->SetPosition(62, 14);
	railGamingBtn = new GuiButton(60, 48);
	railGamingBtn->SetAlignment(ALIGN_LEFT, ALIGN_TOP);
	railGamingBtn->SetPosition(0, 314);
	railGamingBtn->SetIcon(railGamingImg);
	railGamingBtn->SetIconOver(railGamingDarkImg);
	railGamingBtn->SetImageOver(railGamingOverBg);
	railGamingBtn->SetTooltip(railGamingTip);
	railGamingBtn->SetTrigger(trigA);
	railGamingBtn->SetSelectable(false);
	railGamingBtn->SetUpdateCallback(TriggerRailGaming);
	menuWindow->Append(railGamingBtn);

	railLiveData = new GuiImageData(icon_live_png);
	railLiveDarkData = new GuiImageData(icon_live_dark_png);
	railLiveImg = new GuiImage(railLiveData);
	railLiveImg->SetScale(34, 34);
	railLiveImg->SetPosition(13, 7);
	railLiveDarkImg = new GuiImage(railLiveDarkData);
	railLiveDarkImg->SetScale(34, 34);
	railLiveDarkImg->SetPosition(13, 7);
	railLiveOverBg = new GuiImage(4, 4, (GXColor){255, 255, 255, 255});
	railLiveOverBg->SetScaleX(60.0f / 4.0f);
	railLiveOverBg->SetScaleY(48.0f / 4.0f);
	railLiveTip = new GuiTooltip("Live");
	railLiveTip->SetPosition(62, 14);
	railLiveBtn = new GuiButton(60, 48);
	railLiveBtn->SetAlignment(ALIGN_LEFT, ALIGN_TOP);
	railLiveBtn->SetPosition(0, 362);
	railLiveBtn->SetIcon(railLiveImg);
	railLiveBtn->SetIconOver(railLiveDarkImg);
	railLiveBtn->SetImageOver(railLiveOverBg);
	railLiveBtn->SetTooltip(railLiveTip);
	railLiveBtn->SetTrigger(trigA);
	railLiveBtn->SetSelectable(false);
	railLiveBtn->SetUpdateCallback(TriggerRailLive);
	menuWindow->Append(railLiveBtn);

	railPostsData = new GuiImageData(icon_posts_png);
	railPostsDarkData = new GuiImageData(icon_posts_dark_png);
	railPostsImg = new GuiImage(railPostsData);
	railPostsImg->SetScale(34, 34);
	railPostsImg->SetPosition(13, 7);
	railPostsDarkImg = new GuiImage(railPostsDarkData);
	railPostsDarkImg->SetScale(34, 34);
	railPostsDarkImg->SetPosition(13, 7);
	railPostsOverBg = new GuiImage(4, 4, (GXColor){255, 255, 255, 255});
	railPostsOverBg->SetScaleX(60.0f / 4.0f);
	railPostsOverBg->SetScaleY(48.0f / 4.0f);
	railPostsTip = new GuiTooltip("Posts");
	railPostsTip->SetPosition(62, 14);
	railPostsBtn = new GuiButton(60, 48);
	railPostsBtn->SetAlignment(ALIGN_LEFT, ALIGN_TOP);
	railPostsBtn->SetPosition(0, 410);
	railPostsBtn->SetIcon(railPostsImg);
	railPostsBtn->SetIconOver(railPostsDarkImg);
	railPostsBtn->SetImageOver(railPostsOverBg);
	railPostsBtn->SetTooltip(railPostsTip);
	railPostsBtn->SetTrigger(trigA);
	railPostsBtn->SetSelectable(false);
	railPostsBtn->SetUpdateCallback(TriggerRailPosts);
	menuWindow->Append(railPostsBtn);

	accountIcon = new GuiImageData(nav_account_png);
	accountIconOver = new GuiImageData(nav_account_over_png);
	accountIconIn = new GuiImageData(nav_account_in_png);
	accountIconInOver = new GuiImageData(nav_account_in_over_png);
	accountBtnTip = new GuiTooltip(YouTubeOAuthIsSignedIn() ? "Signed In (Sign Out)" : "Sign In");
	accountBtnImg = new GuiImage(accountIcon);
	accountBtnOverImg = new GuiImage(accountIconOver);
	accountBtnInImg = new GuiImage(accountIconIn);
	accountBtnInOverImg = new GuiImage(accountIconInOver);
	accountBtn = new GuiButton(accountBtnImg->GetWidth(), accountBtnImg->GetHeight());
	accountBtn->SetAlignment(ALIGN_RIGHT, ALIGN_TOP);
	accountBtn->SetPosition(-24, 24);
	accountBtnTip->SetPosition(-58, 38);
	accountBtn->SetTooltip(accountBtnTip);
	accountBtn->SetTrigger(trigA);
	accountBtn->SetSelectable(false);
	accountBtn->SetEffectGrow();
	accountBtn->SetUpdateCallback(TriggerYouTubeAccount);
	UpdateAccountButton();
	accountNameTxt = new GuiText(NULL, 15, (GXColor){230, 230, 230, 255});
	accountNameTxt->SetAlignment(ALIGN_RIGHT, ALIGN_TOP);
	accountNameTxt->SetPosition(-68, 34);
	accountNameTxt->SetMaxWidth(180);
	accountNameTxt->SetVisible(false);
	menuWindow->Append(accountNameTxt);
	menuWindow->Append(accountBtn);
	uploadBg = new GuiImage(4, 4, (GXColor){48, 52, 62, 255});
	uploadBg->SetScaleX(30.0f / 4.0f); uploadBg->SetScaleY(30.0f / 4.0f);
	uploadBgO = new GuiImage(4, 4, (GXColor){96, 102, 118, 255});
	uploadBgO->SetScaleX(30.0f / 4.0f); uploadBgO->SetScaleY(30.0f / 4.0f);
	uploadTxt = new GuiText("+", 20, (GXColor){255, 255, 255, 255});
	uploadBtn = new GuiButton(30, 30);
	uploadBtn->SetAlignment(ALIGN_RIGHT, ALIGN_TOP);
	uploadBtn->SetPosition(-208, 27);
	uploadBtn->SetImage(uploadBg); uploadBtn->SetImageOver(uploadBgO); uploadBtn->SetLabel(uploadTxt);
	uploadBtn->SetTrigger(trigA); uploadBtn->SetSelectable(false);
	uploadBtn->SetUpdateCallback(UploadBtnCallback);
	uploadBtn->SetVisible(false);
	menuWindow->Append(uploadBtn);

	/* v1.1.3: Top bar Bell (Notifications) + Subscriptions icons next to '+' */
	topBellData = new GuiImageData(icon_bell_png);
	topSubsData = new GuiImageData(icon_subs_png);
	topVideoData = new GuiImageData(icon_video_sm_png);

	topBellBg = new GuiImage(4, 4, (GXColor){48, 52, 62, 255});
	topBellBg->SetScaleX(30.0f / 4.0f); topBellBg->SetScaleY(30.0f / 4.0f);
	topBellBgO = new GuiImage(4, 4, (GXColor){96, 102, 118, 255});
	topBellBgO->SetScaleX(30.0f / 4.0f); topBellBgO->SetScaleY(30.0f / 4.0f);
	topBellImg = new GuiImage(topBellData);
	topBellImg->SetScale(24, 24); topBellImg->SetPosition(3, 3);
	topBellBtn = new GuiButton(30, 30);
	topBellBtn->SetAlignment(ALIGN_RIGHT, ALIGN_TOP);
	topBellBtn->SetPosition(-246, 27);
	topBellBtn->SetImage(topBellBg); topBellBtn->SetImageOver(topBellBgO); topBellBtn->SetIcon(topBellImg);
	topBellBtn->SetTrigger(trigA); topBellBtn->SetSelectable(false);
	topBellBtn->SetUpdateCallback(TopBellBtnCallback);
	topBellBtn->SetVisible(false);
	menuWindow->Append(topBellBtn);

	topBellBadgeBg = new GuiImage(4, 4, (GXColor){230, 42, 42, 255});
	topBellBadgeBg->SetScaleX(16.0f / 4.0f); topBellBadgeBg->SetScaleY(16.0f / 4.0f);
	topBellBadgeBg->SetAlignment(ALIGN_RIGHT, ALIGN_TOP);
	topBellBadgeBg->SetPosition(-242, 22);
	topBellBadgeBg->SetVisible(false);
	menuWindow->Append(topBellBadgeBg);

	topBellBadgeTxt = new GuiText("", 10, (GXColor){255, 255, 255, 255});
	topBellBadgeTxt->SetAlignment(ALIGN_RIGHT, ALIGN_TOP);
	topBellBadgeTxt->SetPosition(-245, 24);
	topBellBadgeTxt->SetVisible(false);
	menuWindow->Append(topBellBadgeTxt);

	topSubsBg = new GuiImage(4, 4, (GXColor){48, 52, 62, 255});
	topSubsBg->SetScaleX(30.0f / 4.0f); topSubsBg->SetScaleY(30.0f / 4.0f);
	topSubsBgO = new GuiImage(4, 4, (GXColor){96, 102, 118, 255});
	topSubsBgO->SetScaleX(30.0f / 4.0f); topSubsBgO->SetScaleY(30.0f / 4.0f);
	topSubsImg = new GuiImage(topSubsData);
	topSubsImg->SetScale(24, 24); topSubsImg->SetPosition(3, 3);
	topSubsBtn = new GuiButton(30, 30);
	topSubsBtn->SetAlignment(ALIGN_RIGHT, ALIGN_TOP);
	topSubsBtn->SetPosition(-284, 27);
	topSubsBtn->SetImage(topSubsBg); topSubsBtn->SetImageOver(topSubsBgO); topSubsBtn->SetIcon(topSubsImg);
	topSubsBtn->SetTrigger(trigA); topSubsBtn->SetSelectable(false);
	topSubsBtn->SetUpdateCallback(TopSubsBtnCallback);
	topSubsBtn->SetVisible(false);
	menuWindow->Append(topSubsBtn);

	nowPlaying = new GuiText(NULL, 18, (GXColor){255, 255, 255, 255});
	nowPlaying->SetAlignment(ALIGN_RIGHT, ALIGN_TOP);
	nowPlaying->SetPosition(-72, 30);
	nowPlaying->SetMaxWidth(screenwidth-280); // -4 to get it away from Resume text.
	nowPlaying->SetVisible(false);

	// setup MPlayer window
	mplayerWindow = new GuiWindow(screenwidth, screenheight);
	mplayerWindow->Append(videobar);
	mplayerWindow->Append(statusText);

	guiSetup = true;
}

static void StartGuiThreads()
{
	showProgress = 0;
	guiHalt = 1;
	progressThreadHalt = 1;
	screensaverThreadHalt = 1;
	creditsThreadHalt = 1;

	LWP_CreateThread (&guithread, GuiThread, NULL, guistack, 24576, 60);
	LWP_CreateThread (&progressthread, ProgressThread, NULL, progressstack, GUITH_STACK, 60);
	LWP_CreateThread (&screensaverthread, ScreensaverThread, NULL, screensaverstack, GUITH_STACK, 60);
	LWP_CreateThread (&creditsthread, CreditsThread, NULL, creditsstack, GUITH_STACK, 60);
}

static void StopGuiThreads()
{
	showProgress = 0;
	progressThreadHalt = 2;

	if(progressthread != LWP_THREAD_NULL)
	{
		if(LWP_ThreadIsSuspended(progressthread))
			LWP_ResumeThread (progressthread);
		
		// wait for thread to finish
		LWP_JoinThread(progressthread, NULL);
		progressthread = LWP_THREAD_NULL;
	}

	screensaverThreadHalt = 2;

	if(screensaverthread != LWP_THREAD_NULL)
	{
		while(!LWP_ThreadIsSuspended(screensaverthread))
			usleep(THREAD_SLEEP);

		LWP_ResumeThread (screensaverthread);

		// wait for thread to finish
		LWP_JoinThread(screensaverthread, NULL);
		screensaverthread = LWP_THREAD_NULL;
	}

	creditsThreadHalt = 2;

	if(creditsthread != LWP_THREAD_NULL)
	{
		while(!LWP_ThreadIsSuspended(creditsthread))
			usleep(THREAD_SLEEP);

		LWP_ResumeThread (creditsthread);

		// wait for thread to finish
		LWP_JoinThread(creditsthread, NULL);
		creditsthread = LWP_THREAD_NULL;
	}

	guiHalt = 2;

	if(guithread != LWP_THREAD_NULL)
	{
		if(LWP_ThreadIsSuspended(guithread))
			LWP_ResumeThread (guithread);
		
		// wait for thread to finish
		LWP_JoinThread(guithread, NULL);
		guithread = LWP_THREAD_NULL;
	}
}

/****************************************************************************
 * Menu
 ***************************************************************************/

void WiiMenu()
{
	static bool firstboot = true;
	menuMode = 0; // switch to normal GUI mode
	guiShutdown = false;
	FrameTimer = 1;

	SetupGui(); // only once

	// Blacken the screen if we autoboot a file
	if(firstboot)
	{
		if(loadedFile[0] != 0)
		{
			VIDEO_SetBlack(TRUE);
		}
	}

	mainWindow = menuWindow;
	mainWindow->Remove(disabled);
	mainWindow->SetState(STATE_DEFAULT);

	selectLoadedFile = videoImg->IsVisible();

	StartGuiThreads();
	EnableRumble();

	usleep(2000);
	// Load settings (only happens once)
	if(!LoadSettings())
	{
		if(!SaveSettings(NOTSILENT))
		{
			ExitRequested = true;
			return;
		}
	}

	if(menuCurrent == -1)
	{
		menuCurrent = WiiSettings.startArea;
		menuPrevious = WiiSettings.startArea;
		menuUndo = WiiSettings.startArea;
	}
	
	UpdateMenuImages(-1, menuCurrent);

	if(WiiSettings.dvdDisabled)
	{
		dvdBtn->SetVisible(false);
		dvdBtn->SetState(STATE_DISABLED);
		// Keep YouTube TV left-rail layout
	}

	// Init MPlayer path and vars (only happens once)
	if(!InitMPlayer())
	{
		ExitRequested = true;
		return;
	}
	
	// Try to autoboot the file sent by the plugin
	if(firstboot)
	{
		firstboot = false;

		if(loadedFile[0] != 0)
		{
			guiShutdown = true;
			sleep(2); // USB mount delay

			LoadNewFile();

			SuspendParseThread();
			SuspendGui();
		}
		VIDEO_SetBlack(FALSE);
	}
	
	usleep(500);
	ResumeGui();

	ResumeDeviceThread();
	ResumeParseThread();

	usleep(500);

	static bool checkIOS = true;

	if(checkIOS)
	{
		u32 ios = IOS_GetVersion();

		if(!SupportedIOS(ios))
			ErrorPrompt("The current IOS is unsupported. Functionality and/or stability may be adversely affected.");
		//else if(!SaneIOS(ios))
			//ErrorPrompt("The current IOS has been altered (fake-signed). Functionality and/or stability may be adversely affected.");
	}

	checkIOS = false;

	while(!guiShutdown)
	{
		switch (menuCurrent)
		{
			case MENU_BROWSE_VIDEOS:
			case MENU_BROWSE_MUSIC:
			case MENU_BROWSE_ONLINEMEDIA:				
				MenuBrowse(menuCurrent);
				break;
			case MENU_DVD:
				MenuDVD();
				break;
			case MENU_SETTINGS:
				MenuSettings();
				break;
			case MENU_SETTINGS_GLOBAL:
				MenuSettingsGlobal();
				break;
			case MENU_SETTINGS_VIDEOS:
				MenuSettingsVideos();
				break;
			case MENU_SETTINGS_MUSIC:
				MenuSettingsMusic();
				break;
			case MENU_SETTINGS_ONLINEMEDIA:
				MenuSettingsOnlineMedia();
				break;
			case MENU_SETTINGS_DVD:
				MenuSettingsDVD();
				break;
			case MENU_SETTINGS_NETWORK:
				MenuSettingsNetwork();
				break;
			case MENU_SETTINGS_NETWORK_SMB:
				MenuSettingsNetworkSMB();
				break;
			case MENU_SETTINGS_NETWORK_FTP:
				MenuSettingsNetworkFTP();
				break;
			case MENU_SETTINGS_SUBTITLES:
				MenuSettingsSubtitles();
				break;
			default: // unrecognized menu
				MenuBrowse(MENU_BROWSE_VIDEOS);
				break;
		}

		// leaving settings area
		if(menuPrevious >= MENU_SETTINGS && menuCurrent < MENU_SETTINGS)
		{
			ResumeGui();
			if(WiiSettings.saveExit == 0)
				SaveSettings(NOTSILENT);
			SuspendGui();
		}

		usleep(THREAD_SLEEP);
	}

	StopGuiThreads();
	DisableRumble();
	mainWindow = NULL;
	nowPlaying->SetVisible(false);
	StopDeviceThread();
	StopParseThread();

	if(ExitRequested)
		SaveSettings(SILENT);
}

bool BufferingStatusSet()
{
	return statusText->IsVisible();
}

void SetBufferingStatus(int s)
{
	if(s == 0)
	{
		statusText->SetVisible(false);
		return;
	}

	statusText->SetVisible(true);
	wchar_t txt[50];
	swprintf(txt, 50, L"%s (%02d%%)", gettext("Buffering"), s);
	statusText->SetWText(txt);
}

/****************************************************************************
 * MPlayer Menu
 ***************************************************************************/
static void ShowVideoMoreDialog()
{
	bool wasPaused = wiiIsPaused();
	if(!wasPaused) wiiPause();

	bool signedInYt = (YouTubeOAuthIsSignedIn() && strlen(YouTubeGetCurrentVideoId()) == 11);
	GuiWindow dlg(screenwidth, screenheight);
	GuiImage dim(4, 4, (GXColor){0, 0, 0, 185});
	dim.SetScaleX((float)screenwidth / 4.0f);
	dim.SetScaleY((float)screenheight / 4.0f);
	dlg.Append(&dim);

	int panelH = signedInYt ? 456 : 364;
	GuiImage panel(4, 4, (GXColor){24, 24, 28, 255});
	panel.SetScaleX(390.0f / 4.0f);
	panel.SetScaleY((float)panelH / 4.0f);
	panel.SetAlignment(ALIGN_CENTRE, ALIGN_MIDDLE);
	dlg.Append(&panel);

	GuiText hdr("Video Options", 20, (GXColor){255, 255, 255, 255});
	hdr.SetAlignment(ALIGN_CENTRE, ALIGN_MIDDLE);
	hdr.SetPosition(0, -(panelH / 2 - 26));
	dlg.Append(&hdr);


	GuiImage wlBg(4, 4, (GXColor){48, 52, 62, 255});
	wlBg.SetScaleX(330.0f / 4.0f); wlBg.SetScaleY(40.0f / 4.0f);
	GuiImage wlBgO(4, 4, (GXColor){90, 96, 112, 255});
	wlBgO.SetScaleX(330.0f / 4.0f); wlBgO.SetScaleY(40.0f / 4.0f);
	GuiImage exitBg(4, 4, (GXColor){190, 32, 32, 255});
	exitBg.SetScaleX(330.0f / 4.0f); exitBg.SetScaleY(40.0f / 4.0f);
	GuiImage exitBgO(4, 4, (GXColor){230, 62, 62, 255});
	exitBgO.SetScaleX(330.0f / 4.0f); exitBgO.SetScaleY(40.0f / 4.0f);

	int y = -(panelH / 2 - 74);

	GuiImage ccBg(4, 4, (GXColor){48, 52, 62, 255});
	ccBg.SetScaleX(330.0f / 4.0f); ccBg.SetScaleY(40.0f / 4.0f);
	GuiImage ccBgO(4, 4, (GXColor){90, 96, 112, 255});
	ccBgO.SetScaleX(330.0f / 4.0f); ccBgO.SetScaleY(40.0f / 4.0f);
	GuiText ccTxt("Captions (CC)", 14, (GXColor){255, 255, 255, 255});
	ccBg.SetScaleX(106.0f / 4.0f); ccBgO.SetScaleX(106.0f / 4.0f);
	GuiButton ccBtn(106, 40);
	ccBtn.SetAlignment(ALIGN_CENTRE, ALIGN_MIDDLE); ccBtn.SetPosition(-112, y);
	ccBtn.SetImage(&ccBg); ccBtn.SetImageOver(&ccBgO); ccBtn.SetLabel(&ccTxt); ccBtn.SetTrigger(trigA);
	dlg.Append(&ccBtn);
	GuiImage chBg(4, 4, (GXColor){48, 52, 62, 255}); chBg.SetScaleX(106.0f / 4.0f); chBg.SetScaleY(40.0f / 4.0f);
	GuiImage chBgO(4, 4, (GXColor){90, 96, 112, 255}); chBgO.SetScaleX(106.0f / 4.0f); chBgO.SetScaleY(40.0f / 4.0f);
	GuiText chTxt("Chapters", 14, (GXColor){255, 255, 255, 255});
	GuiButton chBtn(106, 40);
	chBtn.SetAlignment(ALIGN_CENTRE, ALIGN_MIDDLE); chBtn.SetPosition(0, y);
	chBtn.SetImage(&chBg); chBtn.SetImageOver(&chBgO); chBtn.SetLabel(&chTxt); chBtn.SetTrigger(trigA);
	dlg.Append(&chBtn);
	char spdLbl[24];
	snprintf(spdLbl, sizeof(spdLbl), "Spd %s", kWtSpeedLabels[g_wtSpeedIdx]);
	GuiImage spBg(4, 4, wt_accent_color()); spBg.SetScaleX(106.0f / 4.0f); spBg.SetScaleY(40.0f / 4.0f);
	GuiImage spBgO(4, 4, (GXColor){90, 110, 150, 255}); spBgO.SetScaleX(106.0f / 4.0f); spBgO.SetScaleY(40.0f / 4.0f);
	GuiText spTxt(spdLbl, 14, (GXColor){255, 255, 255, 255});
	GuiButton spBtn(106, 40);
	spBtn.SetAlignment(ALIGN_CENTRE, ALIGN_MIDDLE); spBtn.SetPosition(112, y);
	spBtn.SetImage(&spBg); spBtn.SetImageOver(&spBgO); spBtn.SetLabel(&spTxt); spBtn.SetTrigger(trigA);
	dlg.Append(&spBtn);
	y += 50;

	bool hasYtId = (strlen(YouTubeGetCurrentVideoId()) == 11);
	GuiImage descBg(4, 4, (GXColor){48, 52, 62, 255}); descBg.SetScaleX(160.0f / 4.0f); descBg.SetScaleY(34.0f / 4.0f);
	GuiImage descBgO(4, 4, (GXColor){90, 96, 112, 255}); descBgO.SetScaleX(160.0f / 4.0f); descBgO.SetScaleY(34.0f / 4.0f);
	GuiText descTxt("Description", 15, (GXColor){255, 255, 255, 255});
	GuiButton descBtn(160, 34);
	descBtn.SetAlignment(ALIGN_CENTRE, ALIGN_MIDDLE); descBtn.SetPosition(-85, y);
	descBtn.SetImage(&descBg); descBtn.SetImageOver(&descBgO); descBtn.SetLabel(&descTxt); descBtn.SetTrigger(trigA);
	static const char *const qB2Names[4] = {"144p", "240p", "360p", "480p"};
	char qBtnLbl[24];
	snprintf(qBtnLbl, sizeof(qBtnLbl), "Qual: %s", qB2Names[(WiiSettings.ytQuality >= 0 && WiiSettings.ytQuality < 4) ? WiiSettings.ytQuality : 2]);
	GuiImage qBg(4, 4, (GXColor){48, 52, 62, 255}); qBg.SetScaleX(160.0f / 4.0f); qBg.SetScaleY(34.0f / 4.0f);
	GuiImage qBgO(4, 4, (GXColor){90, 96, 112, 255}); qBgO.SetScaleX(160.0f / 4.0f); qBgO.SetScaleY(34.0f / 4.0f);
	GuiText qTxt(qBtnLbl, 14, (GXColor){255, 255, 255, 255});
	GuiButton qBtn(160, 34);
	qBtn.SetAlignment(ALIGN_CENTRE, ALIGN_MIDDLE); qBtn.SetPosition(85, y);
	qBtn.SetImage(&qBg); qBtn.SetImageOver(&qBgO); qBtn.SetLabel(&qTxt); qBtn.SetTrigger(trigA);
	if(hasYtId) { dlg.Append(&descBtn); dlg.Append(&qBtn); y += 38; }
	GuiImage cmBg(4, 4, (GXColor){48, 52, 62, 255}); cmBg.SetScaleX(160.0f / 4.0f); cmBg.SetScaleY(34.0f / 4.0f);
	GuiImage cmBgO(4, 4, (GXColor){90, 96, 112, 255}); cmBgO.SetScaleX(160.0f / 4.0f); cmBgO.SetScaleY(34.0f / 4.0f);
	GuiText cmTxt("Comments", 15, (GXColor){255, 255, 255, 255});
	GuiButton cmBtn(160, 34);
	cmBtn.SetAlignment(ALIGN_CENTRE, ALIGN_MIDDLE); cmBtn.SetPosition(-85, y);
	cmBtn.SetImage(&cmBg); cmBtn.SetImageOver(&cmBgO); cmBtn.SetLabel(&cmTxt); cmBtn.SetTrigger(trigA);
	GuiImage lpBg(4, 4, g_wtLoopVideo ? wt_accent_color() : (GXColor){48, 52, 62, 255}); lpBg.SetScaleX(160.0f / 4.0f); lpBg.SetScaleY(34.0f / 4.0f);
	GuiImage lpBgO(4, 4, (GXColor){90, 96, 112, 255}); lpBgO.SetScaleX(160.0f / 4.0f); lpBgO.SetScaleY(34.0f / 4.0f);
	GuiText lpTxt(g_wtLoopVideo ? "Loop: ON" : "Loop: OFF", 14, (GXColor){255, 255, 255, 255});
	GuiButton lpBtn(160, 34);
	lpBtn.SetAlignment(ALIGN_CENTRE, ALIGN_MIDDLE); lpBtn.SetPosition(85, y);
	lpBtn.SetImage(&lpBg); lpBtn.SetImageOver(&lpBgO); lpBtn.SetLabel(&lpTxt); lpBtn.SetTrigger(trigA);
	if(hasYtId) { dlg.Append(&cmBtn); dlg.Append(&lpBtn); y += 38; }
	GuiImage lkBg(4, 4, (GXColor){48, 52, 62, 255}); lkBg.SetScaleX(160.0f / 4.0f); lkBg.SetScaleY(34.0f / 4.0f);
	GuiImage lkBgO(4, 4, (GXColor){90, 96, 112, 255}); lkBgO.SetScaleX(160.0f / 4.0f); lkBgO.SetScaleY(34.0f / 4.0f);
	GuiText lkTxt("Like Video", 15, (GXColor){255, 255, 255, 255});
	GuiButton lkBtn(160, 34);
	lkBtn.SetAlignment(ALIGN_CENTRE, ALIGN_MIDDLE); lkBtn.SetPosition(-85, y);
	lkBtn.SetImage(&lkBg); lkBtn.SetImageOver(&lkBgO); lkBtn.SetLabel(&lkTxt); lkBtn.SetTrigger(trigA);
	GuiImage pcBg(4, 4, (GXColor){48, 52, 62, 255}); pcBg.SetScaleX(160.0f / 4.0f); pcBg.SetScaleY(34.0f / 4.0f);
	GuiImage pcBgO(4, 4, (GXColor){90, 96, 112, 255}); pcBgO.SetScaleX(160.0f / 4.0f); pcBgO.SetScaleY(34.0f / 4.0f);
	GuiText pcTxt("Comment", 15, (GXColor){255, 255, 255, 255});
	GuiButton pcBtn(160, 34);
	pcBtn.SetAlignment(ALIGN_CENTRE, ALIGN_MIDDLE); pcBtn.SetPosition(85, y);
	pcBtn.SetImage(&pcBg); pcBtn.SetImageOver(&pcBgO); pcBtn.SetLabel(&pcTxt); pcBtn.SetTrigger(trigA);
	if(hasYtId) { dlg.Append(&lkBtn); dlg.Append(&pcBtn); y += 38; }
	GuiText wlTxt("Save for Watch Later", 16, (GXColor){255, 255, 255, 255});
	GuiButton wlBtn(330, 40);
	wlBtn.SetAlignment(ALIGN_CENTRE, ALIGN_MIDDLE); wlBtn.SetPosition(0, y);
	wlBtn.SetImage(&wlBg); wlBtn.SetImageOver(&wlBgO); wlBtn.SetLabel(&wlTxt); wlBtn.SetTrigger(trigA);
	if(signedInYt) { dlg.Append(&wlBtn); y += 50; }
	GuiImage plBg(4, 4, (GXColor){48, 52, 62, 255}); plBg.SetScaleX(330.0f / 4.0f); plBg.SetScaleY(40.0f / 4.0f);
	GuiImage plBgO(4, 4, (GXColor){90, 96, 112, 255}); plBgO.SetScaleX(330.0f / 4.0f); plBgO.SetScaleY(40.0f / 4.0f);
	GuiText plTxt("Save to Other Playlist", 16, (GXColor){255, 255, 255, 255});
	GuiButton plBtn(330, 40);
	plBtn.SetAlignment(ALIGN_CENTRE, ALIGN_MIDDLE); plBtn.SetPosition(0, y);
	plBtn.SetImage(&plBg); plBtn.SetImageOver(&plBgO); plBtn.SetLabel(&plTxt); plBtn.SetTrigger(trigA);
	if(signedInYt) { dlg.Append(&plBtn); y += 50; }

	bool hasQueueNav = (g_wtQueueCount > 1 && g_wtQueueIdx >= 0);
	GuiImage pvQBg(4, 4, (GXColor){44, 52, 68, 255}); pvQBg.SetScaleX(76.0f / 4.0f); pvQBg.SetScaleY(40.0f / 4.0f);
	GuiImage pvQBgO(4, 4, (GXColor){84, 96, 122, 255}); pvQBgO.SetScaleX(76.0f / 4.0f); pvQBgO.SetScaleY(40.0f / 4.0f);
	GuiText pvQTxt("< Prev", 12, (GXColor){255, 255, 255, 255});
	GuiButton pvQBtn(76, 40); pvQBtn.SetAlignment(ALIGN_CENTRE, ALIGN_MIDDLE); pvQBtn.SetPosition(-127, y);
	pvQBtn.SetImage(&pvQBg); pvQBtn.SetImageOver(&pvQBgO); pvQBtn.SetLabel(&pvQTxt); pvQBtn.SetTrigger(trigA);
	GuiImage nxQBg(4, 4, (GXColor){44, 52, 68, 255}); nxQBg.SetScaleX(76.0f / 4.0f); nxQBg.SetScaleY(40.0f / 4.0f);
	GuiImage nxQBgO(4, 4, (GXColor){84, 96, 122, 255}); nxQBgO.SetScaleX(76.0f / 4.0f); nxQBgO.SetScaleY(40.0f / 4.0f);
	GuiText nxQTxt("Next >", 12, (GXColor){255, 255, 255, 255});
	GuiButton nxQBtn(76, 40); nxQBtn.SetAlignment(ALIGN_CENTRE, ALIGN_MIDDLE); nxQBtn.SetPosition(127, y);
	nxQBtn.SetImage(&nxQBg); nxQBtn.SetImageOver(&nxQBgO); nxQBtn.SetLabel(&nxQTxt); nxQBtn.SetTrigger(trigA);
	exitBg.SetScaleX((hasQueueNav ? 166.0f : 330.0f) / 4.0f); exitBgO.SetScaleX((hasQueueNav ? 166.0f : 330.0f) / 4.0f);
	GuiText exTxt("Exit Video", 15, (GXColor){255, 255, 255, 255});
	GuiButton exBtn(hasQueueNav ? 166 : 330, 40);
	exBtn.SetAlignment(ALIGN_CENTRE, ALIGN_MIDDLE); exBtn.SetPosition(0, y);
	exBtn.SetImage(&exitBg); exBtn.SetImageOver(&exitBgO); exBtn.SetLabel(&exTxt); exBtn.SetTrigger(trigA);
	if(hasQueueNav) { dlg.Append(&pvQBtn); dlg.Append(&nxQBtn); }
	dlg.Append(&exBtn);
	y += 48;

	GuiText cTxt("Cancel (B)", 15, (GXColor){210, 214, 224, 255});
	GuiButton cBtn(180, 34);
	cBtn.SetAlignment(ALIGN_CENTRE, ALIGN_MIDDLE); cBtn.SetPosition(0, y);
	cBtn.SetLabel(&cTxt); cBtn.SetTrigger(trigA); cBtn.SetTrigger(trigB);
	dlg.Append(&cBtn);

	SuspendGui();
	mainWindow->SetVisible(true);
	mainWindow->SetState(STATE_DEFAULT);
	mainWindow->Append(&dlg);
	ResumeGui();

	int act = 0;
	while(act == 0 && !guiShutdown && controlledbygui == 0)
	{
		usleep(THREAD_SLEEP);
		if(ccBtn.GetState() == STATE_CLICKED) act = 6;
		else if(chBtn.GetState() == STATE_CLICKED) act = 11;
		else if(spBtn.GetState() == STATE_CLICKED) act = 12;
		else if(hasYtId && qBtn.GetState() == STATE_CLICKED) act = 13;
		else if(hasYtId && lpBtn.GetState() == STATE_CLICKED) act = 14;
		else if(hasYtId && descBtn.GetState() == STATE_CLICKED) act = 7;
		else if(hasYtId && cmBtn.GetState() == STATE_CLICKED) act = 8;
		else if(hasYtId && lkBtn.GetState() == STATE_CLICKED) act = 9;
		else if(hasYtId && pcBtn.GetState() == STATE_CLICKED) act = 10;
		else if(signedInYt && wlBtn.GetState() == STATE_CLICKED) act = 2;
		else if(signedInYt && plBtn.GetState() == STATE_CLICKED) act = 5;
		else if(hasQueueNav && pvQBtn.GetState() == STATE_CLICKED) act = 15;
		else if(hasQueueNav && nxQBtn.GetState() == STATE_CLICKED) act = 16;
		else if(exBtn.GetState() == STATE_CLICKED) act = 3;
		else if(cBtn.GetState() == STATE_CLICKED) act = 4;
	}

	SuspendGui();
	mainWindow->Remove(&dlg);
	ResumeGui();

	if(act == 11) ShowChaptersDialog(YouTubeGetCurrentVideoId());
	else if(act == 12) { g_wtSpeedIdx = (g_wtSpeedIdx + 1) % 5; wiiSetSpeed(kWtSpeeds[g_wtSpeedIdx]); }
	else if(act == 13) { WiiSettings.ytQuality = (WiiSettings.ytQuality + 1) % 4; InfoPrompt("Quality Updated", "Applies to the next video you open."); }
	else if(act == 14) { g_wtLoopVideo = !g_wtLoopVideo; if(g_wtLoopVideo) wiiSetLoopOn(); InfoPrompt("Loop Video", g_wtLoopVideo ? "Repeat mode ON for this video!" : "Repeat mode OFF."); }
	else if(act == 7) ShowVideoDescriptionDialog(YouTubeGetCurrentVideoId(), loadedFileDisplay);
	else if(act == 8) { if(!wasPaused && wiiIsPaused()) wiiPause(); ShowVideoCommentsDialog(YouTubeGetCurrentVideoId(), loadedFileDisplay); }
	else if(act == 9) ShowVideoLikeAction(YouTubeGetCurrentVideoId());
	else if(act == 10) ShowVideoCommentAction(YouTubeGetCurrentVideoId());
	else if(act == 6)
	{
		char cerr[128] = {0};
		int nCues = 0;
		ShowAction("Loading captions...");
		bool ok = YouTubeLoadCaptionsInMemory(YouTubeGetCurrentVideoId(), cerr, sizeof(cerr), &nCues);
		CancelAction();
		if(ok)
		{
			WiiSettings.ytCaptionsEnabled = 1;
			char okMsg[96];
			snprintf(okMsg, sizeof(okMsg), "Loaded %d English caption cues! (Auto-CC ON)", nCues);
			InfoPrompt("Captions Loaded", okMsg);
		}
		else
			ErrorPrompt(cerr[0] ? cerr : "No captions available.");
	}
	else if(act == 2)
	{
		char err[128] = {0};
		ShowAction("Saving to Watch Later...");
		bool ok = YouTubeOAuthAddToWatchLater(YouTubeGetCurrentVideoId(), err, sizeof(err));
		CancelAction();
		if(ok) InfoPrompt("Watch Later", "Saved to your private Watch Later playlist on YouTube!");
		else ErrorPrompt(err[0] ? err : "Could not save to Watch Later.");
	}
	else if(act == 5) ShowAddToPlaylistDialog(YouTubeGetCurrentVideoId());
	else if(act == 15 && g_wtQueueIdx > 0)
	{
		strncpy(g_wtAutoNextVid, g_wtQueueIds[g_wtQueueIdx - 1], 15); g_wtAutoNextVid[15] = 0;
		strncpy(g_wtAutoNextTitle, g_wtQueueTitles[g_wtQueueIdx - 1], 127); g_wtAutoNextTitle[127] = 0;
		StopMPlayerFile(); return;
	}
	else if(act == 16 && g_wtQueueIdx + 1 < g_wtQueueCount)
	{
		strncpy(g_wtAutoNextVid, g_wtQueueIds[g_wtQueueIdx + 1], 15); g_wtAutoNextVid[15] = 0;
		strncpy(g_wtAutoNextTitle, g_wtQueueTitles[g_wtQueueIdx + 1], 127); g_wtAutoNextTitle[127] = 0;
		StopMPlayerFile(); return;
	}
	else if(act == 3)
	{
		StopMPlayerFile();
		return;
	}

	SuspendGui();
	mainWindow->SetVisible(false);
	mainWindow->SetState(STATE_DISABLED);
	ResumeGui();
	if(!wasPaused && controlledbygui == 0 && wiiIsPaused()) wiiPause();
}

void MPlayerMenu()
{
	guiShutdown = false;
	mainWindow = mplayerWindow;

	mainWindow->SetVisible(false);
	mainWindow->SetState(STATE_DISABLED);

	HideVideoVolumeLevelBar();
	
	if(strncmp(loadedFile, "http:", 5) == 0 && strstr(loadedFile, "/stream/") == NULL)
	{
		videobar->Remove(videobarBackwardBtn);
		videobar->Remove(videobarForwardBtn);
	}
	else
	{
		videobar->Append(videobarBackwardBtn);
		videobar->Append(videobarForwardBtn);
	}
	
	menuMode = 1; // switch to MPlayer GUI mode
	EnableRumble();

	videobarPauseImg->SetImage(actionbarPause);
	videobarPauseTip->SetText("Pause");

	int remoteTick = 0;
	double lastRemotePos = -1.0;
	double lastKnownPos = 0.0;
	double lastKnownLen = 0.0;
	int resumeTick = 0;
	bool resumeChecked = false;
	bool autoCcDone = false;
	g_wtSpeedIdx = 1;
	const char *initYtVid = YouTubeGetCurrentVideoId();
	if(initYtVid && strlen(initYtVid) == 11)
	{
		strncpy(g_miniVidId, initYtVid, 15);
		g_miniVidId[15] = 0;
		strncpy(g_miniTitle, loadedFileDisplay, 127);
		g_miniTitle[127] = 0;
		g_miniActive = true;
	}
	char lastRemoteState[24] = {0};
	const char *activeCode = YouTubeGetActiveRemoteCode();
	/* Avoid blocking HTTPS TLS handshake at t=0.1s right as playback starts!
	 * First report/poll runs after 5s once audio/video buffers have settled,
	 * then polls every 5s (instead of every 1.5s) to prevent Wii CPU/TLS stalls. */
	while(controlledbygui == 0)
	{
		CheckSleepTimer();
		if(g_videoMoreRequested)
		{
			g_videoMoreRequested = false;
			ShowVideoMoreDialog();
			if(controlledbygui != 0) break;
		}
		usleep(200000);
		/* v1.1.1-beta5: True Shorts / Feed Swipe via Wii Remote 1 (Prev) / 2 (Next) */
		if(g_wtQueueCount > 1 && g_wtQueueIdx >= 0 && controlledbygui == 0)
		{
			for(int wp = 0; wp < 4; wp++)
			{
				u32 wd = userInput[wp].wpad ? userInput[wp].wpad->btns_d : 0;
				u16 pd = userInput[wp].pad.btns_d;
				if((wd & WPAD_BUTTON_B) || (pd & PAD_BUTTON_B))
				{
					if(mainWindow->IsVisible())
					{
						SuspendGui();
						mainWindow->SetVisible(false);
						mainWindow->SetState(STATE_DISABLED);
						ResumeGui();
					}
				}
				if((wd & WPAD_BUTTON_1) && g_wtQueueIdx > 0)
				{
					strncpy(g_wtAutoNextVid, g_wtQueueIds[g_wtQueueIdx - 1], 15); g_wtAutoNextVid[15] = 0;
					strncpy(g_wtAutoNextTitle, g_wtQueueTitles[g_wtQueueIdx - 1], 127); g_wtAutoNextTitle[127] = 0;
					StopMPlayerFile(); break;
				}
				else if((wd & WPAD_BUTTON_2) && g_wtQueueIdx + 1 < g_wtQueueCount)
				{
					strncpy(g_wtAutoNextVid, g_wtQueueIds[g_wtQueueIdx + 1], 15); g_wtAutoNextVid[15] = 0;
					strncpy(g_wtAutoNextTitle, g_wtQueueTitles[g_wtQueueIdx + 1], 127); g_wtAutoNextTitle[127] = 0;
					StopMPlayerFile(); break;
				}
			}
			if(controlledbygui != 0) break;
		}

		/* SponsorBlock auto-skip hook (controlled by Settings -> SponsorBlock Auto-Skip) */
		static char sbLoadedVid[16] = {0};
		static YTSponsorSegment sbSegs[8];
		static bool sbSkipped[8] = {false};
		static int sbCount = 0;
		const char *curYtVid = YouTubeGetCurrentVideoId();
		if(WiiSettings.ytSponsorBlock && curYtVid && strlen(curYtVid) == 11)
		{
			if(strcmp(sbLoadedVid, curYtVid) != 0)
			{
				strncpy(sbLoadedVid, curYtVid, 15);
				sbLoadedVid[15] = 0;
				memset(sbSkipped, 0, sizeof(sbSkipped));
				sbCount = YouTubeFetchSponsorBlock(curYtVid, sbSegs, 8);
			}
			if(sbCount > 0 && !wiiIsPaused())
			{
				double curSbPos = wiiGetTimePos();
				for(int si = 0; si < sbCount; si++)
				{
					if(!sbSkipped[si] && curSbPos >= (double)sbSegs[si].start && curSbPos < (double)sbSegs[si].end - 1.0)
					{
						sbSkipped[si] = true;
						wiiSeekPos((int)sbSegs[si].end + 1);
						break;
					}
				}
			}
		}

		/* v1.1.0-beta1: Auto-load Captions & Resume Watching */
		if(!autoCcDone && WiiSettings.ytCaptionsEnabled && curYtVid && strlen(curYtVid) == 11 && wiiGetTimePos() > 2.0)
		{
			autoCcDone = true;
			char cerr[96] = {0};
			int nCues = 0;
			YouTubeLoadCaptionsInMemory(curYtVid, cerr, sizeof(cerr), &nCues);
		}
		if(controlledbygui == 0)
		{
			double tp = wiiGetTimePos();
			double tl = wiiGetTimeLength();
			if(tp > 0.0) lastKnownPos = tp;
			if(tl > 0.0) lastKnownLen = tl;
		}
		if(!resumeChecked && controlledbygui == 0 && curYtVid && strlen(curYtVid) == 11 && lastKnownPos > 1.0)
		{
			resumeChecked = true;
			int rpos = YouTubeGetResumePos(curYtVid);
			if(rpos > 15 && (lastKnownLen <= 0.0 || rpos < (int)lastKnownLen - 15))
			{
				bool wasP = wiiIsPaused();
				if(!wasP) wiiPause();
				SuspendGui();
				mainWindow->SetVisible(true);
				mainWindow->SetState(STATE_DEFAULT);
				ResumeGui();
				char rmsg[96];
				snprintf(rmsg, sizeof(rmsg), "Resume this video at %d:%02d?", rpos / 60, rpos % 60);
				int rch = WindowPrompt("Resume Watching", rmsg, "Resume", "Start Over");
				SuspendGui();
				mainWindow->SetVisible(false);
				mainWindow->SetState(STATE_DISABLED);
				ResumeGui();
				if(rch == 1 && controlledbygui == 0) wiiSeekPos(rpos);
				else if(rch == 2) YouTubeSaveResumePos(curYtVid, 0);
				if(!wasP && controlledbygui == 0 && wiiIsPaused()) wiiPause();
			}
		}
		if(controlledbygui == 0 && curYtVid && strlen(curYtVid) == 11 && (++resumeTick % 20 == 0) && !wiiIsPaused())
		{
			int sp = (int)lastKnownPos;
			if(sp > 15) YouTubeSaveResumePos(curYtVid, sp);
		}

		activeCode = YouTubeGetActiveRemoteCode();
		if(activeCode && (++remoteTick >= 10) && (remoteTick % 10 == 0))
		{
			double curPos = wiiGetTimePos();
			const char *st = wiiIsPaused() ? "paused" : "playing";
			lastRemotePos = curPos;
			if(strcmp(st, lastRemoteState) != 0)
			{
				YouTubeRemoteReportState(activeCode, st, loadedFileDisplay, "");
				strcpy(lastRemoteState, st);
			}
			char rvid[24] = {0}, rtitle[128] = {0};
			int rc = YouTubeRemotePoll(activeCode, rvid, sizeof(rvid), rtitle, sizeof(rtitle));
			if(rc == 2) { StopMPlayerFile(); }
			else if(rc == 3) { wiiPause(); }
			else if(rc == 4) { int np = (int)curPos - 10; if(np < 0) np = 0; wiiSeekPos(np); }
			else if(rc == 5) { wiiSeekPos((int)curPos + 10); }
		}

		if(isInserted[DEVICE_DVD] && dvdLastUsed && wiiIsPaused() && 
			diff_sec(dvdLastUsed, gettime()) > 60)
		{
			DI_StopMotor();
			dvdLastUsed = 0;
			ISO9660_Unmount("dvd:");
		}
	}

	{
		const char *endYtVid = YouTubeGetCurrentVideoId();
		if(endYtVid && strlen(endYtVid) == 11 && lastKnownPos > 0.0)
		{
			if(lastKnownLen > 0.0 && lastKnownPos + 15.0 >= lastKnownLen)
				YouTubeSaveResumePos(endYtVid, 0);
			else if(lastKnownPos > 15.0)
				YouTubeSaveResumePos(endYtVid, (int)lastKnownPos);
		}
	}
	if(activeCode)
	{
		const char *endState = (lastKnownLen > 0.0 && lastKnownPos + 2.0 >= lastKnownLen) ? "complete" : "stopped";
		YouTubeRemoteReportState(activeCode, endState, loadedFileDisplay, "");
	}
	if(WiiSettings.ytAutoPlay && g_wtQueueIdx >= 0 && g_wtQueueIdx + 1 < g_wtQueueCount && lastKnownLen > 0.0 && lastKnownPos + 20.0 >= lastKnownLen)
	{
		strncpy(g_wtAutoNextVid, g_wtQueueIds[g_wtQueueIdx + 1], 15); g_wtAutoNextVid[15] = 0;
		strncpy(g_wtAutoNextTitle, g_wtQueueTitles[g_wtQueueIdx + 1], 127); g_wtAutoNextTitle[127] = 0;
	}
	YouTubeClearCaptionsInMemory();
	g_ytReloadRecommended = true;
	DisableRumble();
	mainWindow = NULL;
}
