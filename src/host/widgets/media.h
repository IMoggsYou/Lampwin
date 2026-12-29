// SPDX-License-Identifier: GPL-3.0-or-later
// MacWin - Copyright (C) 2026 IMoggsYou. Created by IMoggsYou: https://github.com/IMoggsYou/Lampwin

#pragma once
#include <windows.h>
#include <atomic>
#include <deque>
#include <mutex>
#include <memory>
#include <string>
#include <thread>
#include <vector>

// "Now playing" for its widget and the island: the music that Windows' own media controls
// know about (the volume flyout, the lock screen) - the song, its artist and the app playing
// it. Only music apps count (Spotify, Apple Music, Amazon Music, TIDAL, YouTube Music, and
// YouTube when asked for): a film or a video call never shows up. Read on this PC only;
// nothing is sent anywhere.
namespace widgets {

struct MediaInfo {
    bool present = false;   // something is playing or paused
    bool playing = false;
    std::wstring title, artist, app;
    std::wstring source;    // the app's id in the media controls (its AppUserModelId)
    uint64_t session = 0;   // worker-owned session generation, never a COM pointer
    // Only with details (the island): the cover as the app gives it (an image file's bytes;
    // none when it has no cover) - the same pointer as long as the song is the same - and
    // where the song is: `position` at `updated` (a FILETIME, UTC), both in 100 ns units;
    // `duration` 0 when the app doesn't say.
    std::shared_ptr<const std::vector<BYTE>> art;
    INT64 position = 0, duration = 0, updated = 0;
    std::wstring album;

    bool SameTrack(const MediaInfo& other) const {
        return present && other.present && title == other.title && artist == other.artist &&
               source == other.source && album == other.album && duration == other.duration;
    }

    bool operator==(const MediaInfo& o) const = default;
};

// Some sessions publish a title before their thumbnail stream is ready. Reuse
// a successful result and back off while an unchanged track still has no art.
struct CoverRetry {
    ULONGLONG next = 0;
    unsigned delay = 2000;

    bool Needed(bool same, bool cached, ULONGLONG now) {
        if (!same) {
            delay = 2000;
            next = 0;
        } else if (cached || now < next) return false;
        next = now + delay;
        if (delay < 32000) delay *= 2;
        return true;
    }
};

enum class MediaCommand { PlayPause, Next, Previous };

class MediaCommands {
public:
    bool Push(MediaCommand button, const MediaInfo& visible) {
        if (!visible.present || !visible.session || visible.source.empty()) return false;
        std::lock_guard guard(lock_);
        if (queue_.size() >= 32) return false;
        queue_.push_back({button, visible.session, visible.source});
        return true;
    }

    bool Pop(const MediaInfo& current, MediaCommand* button) {
        std::lock_guard guard(lock_);
        while (!queue_.empty()) {
            const auto& item = queue_.front();
            const bool valid = current.present && item.session == current.session && item.source == current.source;
            *button = item.button;
            queue_.pop_front();
            if (valid) return true;
        }
        return false;
    }

private:
    struct Request { MediaCommand button; uint64_t session; std::wstring source; };
    std::mutex lock_;
    std::deque<Request> queue_;
};

// Asks Windows every 2 seconds on a thread of its own, only while it runs (a Now playing
// widget is on screen, the island is on).
class MediaWatcher {
public:
    ~MediaWatcher() { Stop(); }
    // `target` gets `message` with a new MediaInfo* in lParam (the receiver deletes it): at
    // once, then whenever it changes. `details`: the cover and the timeline too. `youtube`:
    // videos on YouTube count as music too.
    void Start(HWND target, UINT message, bool details = false, bool youtube = false);
    void Stop();
    bool Running() const { return thread_.joinable(); }
    void SetYouTube(bool youtube);
    // Play, pause or skip in the app shown (not in whatever Windows' media keys would reach,
    // which may be a film); false when the watcher isn't running.
    bool Send(MediaCommand command, const MediaInfo& visible);

private:
    struct Shared {
        std::atomic<bool> youtube{false};
        MediaCommands commands;
        HANDLE stop = nullptr, wake = nullptr;
        ~Shared();
    };
    std::thread thread_;
    std::shared_ptr<Shared> shared_;
};

// The app's name from its media session id ("Spotify.exe", "MSEdge",
// "SpotifyAB.SpotifyMusic_zpdnekdrzrea0!Spotify"); empty when it can't be told.
std::wstring MediaAppName(const std::wstring& appUserModelId);

// What a media session is: music from a music app (or YouTube Music in a browser, which
// gives an album), a YouTube video (a browser session with a channel but no album), or
// something else (a film, a call, a game).
enum class MediaKind { Other, Music, Video };
MediaKind ClassifyMedia(const std::wstring& appUserModelId, const std::wstring& artist, const std::wstring& album);

}  // namespace widgets
