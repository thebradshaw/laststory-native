// SETUP's Soundtrack page: the game's music, played from the player's own unpacked disc (game/files/sound/stream).
// Nothing of the game's is in this program: it reads the disc's BRSTM files (DSP-ADPCM) and decodes them itself.
#pragma once
#include <string>
#include <vector>

namespace soundtrack {
struct Track {
    std::string file;                                // in game/files/sound/stream
    std::string title, group;                        // as shown
    int rate = 0;
    float seconds = 0;                               // as it plays here: loops twice through (or more, when short), fading
    bool loops = false;
};
const std::vector<Track>& tracks();                  // those on this disc, in the page's order; looked for again with look()
void look();

bool start();                                        // the sound device; false: nowhere to play
void play(int track);                                // from the start; it goes on to the next when done
void stop();                                         // fading out
void pause(bool paused);
bool paused();
void seek(float seconds);                            // by so much, back or on
int playing();                                       // the track, or -1
float position();                                    // seconds into it
bool sounding();                                     // playing or still fading out: SETUP's own music waits
void tick(float dt);                                 // every frame: fades, and on to the next
}  // namespace soundtrack
