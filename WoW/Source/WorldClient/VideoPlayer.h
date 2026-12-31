#ifndef WOW_SOURCE_WORLDCLIENT_VIDEOPLAYER_H
#define WOW_SOURCE_WORLDCLIENT_VIDEOPLAYER_H

#include <cstdint>
#include <string>
#include <vector>

// YouTube's own embedded player, in a browser nobody sees (Microsoft Edge WebView2), with its picture handed over as
// pixels. Nothing is downloaded or cut out of YouTube: the player plays the video, its ads included, and says where it is.
// Only a video's 11 letters ever get here, never an address, and the browser can go nowhere else.
//
// Everything runs on a thread of its own; the calls below only leave a note for it and never wait, but for Close.
// Windows 10 1809 or later with the WebView2 runtime; anywhere else (Wine, old Windows) the state is Unavailable.
// Knows nothing of the game: tc-lplus clientedits/mados/test_video_player.py builds it on its own.
namespace VideoPlayer {
    constexpr uint32_t WIDTH = 1024;
    constexpr uint32_t HEIGHT = 512;             // a texture has to be a power of two: 16:9 squeezed into 2:1
    constexpr float SHAPE = 9.0f / 16.0f;        // how high to show it, for how wide

    enum class State : uint8_t {
        Off,            // no browser
        Starting,
        Idle,           // nothing asked for
        Loading,        // or buffering, or an ad
        Playing,
        Ended,
        Failed,         // this video: error says why
        Unavailable,    // no browser on this machine
    };

    struct Status {
        State state = State::Off;
        std::string id;
        double at = 0.0;        // seconds into the video
        double length = 0.0;    // seconds, 0 = not known yet
        int32_t error = 0;      // YouTube's: 2 bad id, 5 player, 100 gone, 101/150 may not be embedded, 153 identity
    };

    // What Ask found out about a video.
    struct Answer {
        std::string id;
        bool good = false;
        bool live = false;
        double length = 0.0;
        std::string title;      // UTF-8
        int32_t error = 0;      // YouTube's, or -1 when it took too long, -2 when there is no browser
    };

    bool IsId(const char* id);                      // 11 of A-Z a-z 0-9 _ -
    std::string FindId(const std::string& text);    // out of an address or a bare id; empty when there is none

    void Play(const std::string& id, double at);    // from the beginning of its work, also when it is the same video again;
                                                    // starts the browser if need be; at: seconds into the video
    void Stop();                                    // the picture goes, the browser stays
    void SetVolume(int32_t percent);
    void Ask(const std::string& id);                // length and title, silently; one at a time, the last one counts
    bool TakeAnswer(Answer& answer);
    Status GetStatus();
    // A picture newer than the last one taken: b g r a, top row first, and behind it the same at half the size, and so
    // on down to one pixel. Level says where in the pixels each of them starts.
    bool TakePicture(std::vector<uint32_t>& pixels);
    uint32_t Level(uint32_t level, uint32_t& width, uint32_t& height);
    void Close();                                   // the browser goes
}

#endif
