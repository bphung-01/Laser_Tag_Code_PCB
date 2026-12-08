// duel.c
// Cowboy duel between two boards over Wi-Fi. See duel.h.

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "duel.h"
#include "audio.h"
#include "fpga.h"
#include "imu.h"
#include "lcd.h"
#include "lcd_ui.h"
#include "web.h"
#include "STM32L432KC_GPIO.h"
#include "STM32L432KC_RCC.h"
#include "sounds/draw_sound.h"
#include "sounds/intro_sound.h"
#include "sounds/shot_sound.h"
#include "sounds/hit_sound.h"
#include "sounds/win_sound.h"
#include "sounds/lose_sound.h"

#if DRAW_SOUND_RATE != AUDIO_SAMPLE_RATE || INTRO_SOUND_RATE != AUDIO_SAMPLE_RATE
#error "draw/intro sound sample rate doesn't match AUDIO_SAMPLE_RATE (8000 Hz)"
#endif
#if HIT_SOUND_RATE != AUDIO_SAMPLE_RATE || SHOT_SOUND_RATE != AUDIO_SAMPLE_RATE
#error "hit/shot sound sample rate doesn't match AUDIO_SAMPLE_RATE (8000 Hz)"
#endif
#if WIN_SOUND_RATE != AUDIO_SAMPLE_RATE || LOSE_SOUND_RATE != AUDIO_SAMPLE_RATE
#error "win/lose sound sample rate doesn't match AUDIO_SAMPLE_RATE (8000 Hz)"
#endif

// 1 on Board 1, 2 on Board 2. Must match the FPGA's MY_ID.
#define PLAYER 2

typedef enum {
    ST_IDLE,     // waiting for the phone page or SW3
    ST_INTRO,    // intro sound playing
    ST_WAIT,     // random silence before DRAW
    ST_DRAWN,    // DRAW played, waiting for the shot
    ST_SHOT,     // shot fired, waiting for the hit
    ST_RESULT    // result shown, still listening for the other board's LOST
} duel_state_t;

static duel_state_t state = ST_IDLE;
static uint32_t round_no   = 0;
static uint32_t t_phase    = 0;    // when the intro / wait started
static uint32_t wait_ms    = 0;    // this round's random wait
static uint32_t t_draw     = 0;
static uint32_t t_fire     = 0;
static int32_t  shot_elev  = 0;
static uint32_t rng = 1;

// Sounds waiting to play after the current one
#define SOUND_Q_SIZE 3
typedef struct { const uint8_t *data; uint32_t len; } sound_t;
static sound_t sound_q[SOUND_Q_SIZE];
static int     sound_q_count = 0;

static int      btn_stable = 1, btn_last = 1;
static uint32_t btn_changed_ms = 0;

static uint32_t rand32(void) {          // xorshift32
    rng ^= rng << 13;
    rng ^= rng >> 17;
    rng ^= rng << 5;
    return rng;
}

// Plays now, or after the sounds already waiting (dropped if full)
static void queueSound(const uint8_t *data, uint32_t len) {
    if (sound_q_count == 0 && !audioBusy()) {
        audioPlay(data, len);
    } else if (sound_q_count < SOUND_Q_SIZE) {
        sound_q[sound_q_count].data = data;
        sound_q[sound_q_count].len  = len;
        sound_q_count++;
    }
}

static void clearSoundQueue(void) {
    sound_q_count = 0;
}

// Call every loop: starts the next waiting sound once the last one is done.
static void serviceSoundQueue(void) {
    if (sound_q_count == 0 || audioBusy()) return;
    sound_t s = sound_q[0];
    for (int i = 1; i < sound_q_count; i++) sound_q[i - 1] = sound_q[i];
    sound_q_count--;
    audioPlay(s.data, s.len);
}

// SW3 with a 30 ms debounce. Returns 1 once per press.
static int startPressed(uint32_t now) {
    int b = digitalRead(DUEL_START_BTN);
    if (b != btn_last) {
        btn_last = b;
        btn_changed_ms = now;
    } else if (b != btn_stable && (now - btn_changed_ms) >= 30) {
        btn_stable = b;
        return !b;                      // active low
    }
    return 0;
}

// "Round 3" for the LCD's first line
static void roundLine(char *buf, int size) {
    snprintf(buf, size, "Round %lu", (unsigned long)round_no);
}

// "Shot 344 ms" style LCD line
static void msLine(char *buf, int size, const char *label, uint32_t ms) {
    snprintf(buf, size, "%s %lu ms", label, (unsigned long)ms);
}

// Link messages: START,<wait>  ACK,<wait>  LOST,<why>  LINK,<0|1>

typedef enum {
    RES_NONE, RES_WIN, RES_LOSE, RES_NO_WINNER, RES_NO_LINK
} result_t;

// Why a board lost (also the number sent in LOST)
enum { WHY_NONE, WHY_HIT, WHY_EARLY, WHY_SWING, WHY_AIM, WHY_SLOW };

#define LOST_SENDS        3
#define LOST_SEND_GAP_MS 50

static const int player     = PLAYER;    // this board: 1 or 2
static int      link_up     = 0;         // the two ESPs are connected
static int      leader      = 0;         // this board started the round
static int      acked       = 0;         // leader: the other board answered
static int      start_tries = 0;
static uint32_t t_start_sent = 0;
static uint32_t start_wait   = 0;        // the wait in the last START sent
static result_t result      = RES_NONE;
static int      my_why      = WHY_NONE;  // why this board lost
static int      other_why   = WHY_NONE;  // why the other board lost
static int      shot_fired  = 0;
static int      lost_left   = 0;         // LOST copies still to send
static uint32_t t_lost_sent = 0;
static uint32_t t_result    = 0;

static int otherPlayer(void) {
    return (player == 1) ? 2 : 1;
}

// "P2 fired early" style text for the winner's LCD (up to 16 characters)
static const char *otherWhyText(int why) {
    switch (why) {
    case WHY_HIT:   return "got hit";
    case WHY_EARLY: return "fired early";
    case WHY_SWING: return "swung early";
    case WHY_AIM:   return "aimed badly";
    case WHY_SLOW:  return "too slow";
    default:        return "lost";
    }
}

// The loser's second LCD line
static const char *myWhyText(int why) {
    switch (why) {
    case WHY_EARLY: return "Fired too early";
    case WHY_SWING: return "Swung too early";
    case WHY_AIM:   return (shot_elev > 0) ? "Aimed too high" : "Aimed too low";
    case WHY_SLOW:  return "No shot fired";
    default:        return "";
    }
}

static void sendMsg(const char *type, uint32_t value) {
    char msg[24];
    snprintf(msg, sizeof msg, "%s,%lu", type, (unsigned long)value);
    linkSend(msg);
}

static void showIdle(void) {
    char l1[LCD_UI_LINE], l2[LCD_UI_LINE];
    snprintf(l1, sizeof l1, "Cowboy Duel  P%d", player);
    if (link_up) snprintf(l2, sizeof l2, "Start on phone");
    else         snprintf(l2, sizeof l2, "Waiting for P%d", otherPlayer());
    lcdUiShow(l1, l2);
}

static uint32_t randomWait(uint32_t now) {
    rng ^= DWT->CYCCNT ^ (now * 2654435761u);   // human timing -> random
    if (rng == 0) rng = 1;
    return DUEL_WAIT_MIN_MS + rand32() % (DUEL_WAIT_MAX_MS - DUEL_WAIT_MIN_MS + 1);
}

// Starts the intro (leader after sending START, other board after ACK)
static void beginRound(uint32_t now, uint32_t wait) {
    round_no++;
    wait_ms     = wait;
    result      = RES_NONE;
    my_why      = WHY_NONE;
    other_why   = WHY_NONE;
    shot_fired  = 0;
    lost_left   = 0;
    clearSoundQueue();
    (void)fpgaFirePending();            // drop anything from before the round
    (void)fpgaHitPending();
    imuSwingReset();

    char line[LCD_UI_LINE];
    roundLine(line, sizeof line);
    lcdUiShow(line, "Get ready...");

    audioPlay(intro_sound, INTRO_SOUND_LENGTH);
    t_phase = now;
    state = ST_INTRO;
}

static void sendStart(uint32_t now) {
    start_wait = randomWait(now);
    sendMsg("START", start_wait);
    t_start_sent = now;
}

static void leaderStart(uint32_t now) {
    leader      = 1;
    acked       = 0;
    start_tries = 1;
    sendStart(now);
    beginRound(now, start_wait);
}

static void enterResult(uint32_t now, result_t r) {
    result   = r;
    t_result = now;
    state    = ST_RESULT;
}

static void win(uint32_t now) {
    int before_draw = (state == ST_INTRO || state == ST_WAIT);
    enterResult(now, RES_WIN);
    clearSoundQueue();
    if (before_draw) audioPlay(win_sound, WIN_SOUND_LENGTH);   // cuts the intro
    else             queueSound(win_sound, WIN_SOUND_LENGTH);  // after the "pew"

    char l2[LCD_UI_LINE];
    if (other_why == WHY_HIT && shot_fired) {
        msLine(l2, sizeof l2, "Shot", t_fire - t_draw);
    } else {
        snprintf(l2, sizeof l2, "P%d %s", otherPlayer(), otherWhyText(other_why));
    }
    lcdUiSetRest("YOU WIN!", l2);
    lcdUiAlert(now, "** YOU WIN! **");
}

static void lose(uint32_t now, int why) {
    my_why = why;
    sendMsg("LOST", (uint32_t)why);     // first copy right away
    lost_left   = LOST_SENDS - 1;
    t_lost_sent = now;
    enterResult(now, RES_LOSE);

    if (why == WHY_HIT) {
        char l2[LCD_UI_LINE];
        msLine(l2, sizeof l2, "Hit at", now - t_draw);
        lcdUiSetRest("YOU LOSE", l2);
        lcdUiHit(now);
        // After the "pew" (if still playing): hit sound, then "you lose"
        queueSound(hit_sound,  HIT_SOUND_LENGTH);
        queueSound(lose_sound, LOSE_SOUND_LENGTH);
    } else {
        lcdUiSetRest("YOU LOSE", myWhyText(why));
        lcdUiAlert(now, (why == WHY_SLOW) ? "Too slow!" : "!! MISFIRE !!");
        audioBeep(400);             // buzz; also stops any sound playing
        clearSoundQueue();
        queueSound(lose_sound, LOSE_SOUND_LENGTH);   // right after the buzz
    }
}

static void noWinner(uint32_t now, const char *why) {
    enterResult(now, RES_NO_WINNER);
    lcdUiShow("NO WINNER", why);
}

static void noLink(void) {
    audioBeep(150);                 // short beep; also stops the intro
    result = RES_NO_LINK;
    leader = 0;
    char l1[LCD_UI_LINE];
    snprintf(l1, sizeof l1, "No link to P%d", otherPlayer());
    lcdUiShow(l1, "Check Wi-Fi");
    state = ST_IDLE;
}

// START from the other board: answer ACK and start the same round.
static void onStart(uint32_t wait, uint32_t now) {
    if (wait < DUEL_WAIT_MIN_MS || wait > DUEL_WAIT_MAX_MS) return;
    // Both boards pressed Start at the same moment: player 1 leads.
    if (leader && !acked && player == 1 && (state == ST_INTRO || state == ST_WAIT)) return;

    leader = 0;
    acked  = 1;
    sendMsg("ACK", wait);
    beginRound(now, wait);
}

// The other board started rtt/2 later, so move our DRAW by that much
static void onAck(uint32_t wait, uint32_t now) {
    if (!leader || acked || wait != start_wait) return;
    if (state != ST_INTRO && state != ST_WAIT) return;

    uint32_t rtt = now - t_start_sent;
    acked    = 1;
    wait_ms += rtt / 2;
}

static void onLost(int why, uint32_t now) {
    switch (state) {
    case ST_INTRO:
    case ST_WAIT:
    case ST_DRAWN:
    case ST_SHOT:
        other_why = why;
        win(now);
        break;

    case ST_RESULT:
        // We had already lost too; repeats of a counted LOST are ignored
        if (result == RES_LOSE && other_why == WHY_NONE) {
            other_why = why;
            noWinner(now, (my_why == WHY_HIT && why == WHY_HIT) ? "Both got hit"
                                                                : "Both lost");
        }
        break;

    default:
        break;                          // a late repeat after the round
    }
}

void duelInit(void) {
    pinMode(DUEL_START_BTN, GPIO_INPUT);
    pinResistor(DUEL_START_BTN, GPIO_PULL_UP);
    showIdle();
}

void duelWebStart(uint32_t now) {
    if (state == ST_IDLE) leaderStart(now);
}

void duelLinkLine(const char *msg, uint32_t now) {
    const char *comma = strchr(msg, ',');
    if (!comma) return;
    uint32_t value = (uint32_t)strtoul(comma + 1, NULL, 10);
    int      n     = (int)(comma - msg);

    if (n == 5 && strncmp(msg, "START", 5) == 0) {
        onStart(value, now);
    } else if (n == 3 && strncmp(msg, "ACK", 3) == 0) {
        onAck(value, now);
    } else if (n == 4 && strncmp(msg, "LOST", 4) == 0) {
        onLost((int)value, now);
    } else if (n == 4 && strncmp(msg, "LINK", 4) == 0) {
        int up = value ? 1 : 0;
        if (up != link_up) {
            link_up = up;
            if (state == ST_IDLE && result == RES_NONE) showIdle();
        }
    }
}

void duelStatusLine(char *buf, int size, uint32_t now) {
    (void)now;
    int phase;
    switch (state) {
    case ST_INTRO:
    case ST_WAIT:   phase = 1; break;
    case ST_DRAWN:
    case ST_SHOT:   phase = 2; break;
    case ST_RESULT: phase = 3; break;
    default:        phase = (result != RES_NONE) ? 3 : 0; break;
    }
    int why = (result == RES_WIN)  ? other_why
            : (result == RES_LOSE) ? my_why : WHY_NONE;
    unsigned long shot = shot_fired ? (unsigned long)(t_fire - t_draw) : 0ul;

    snprintf(buf, size, "DL,%d,%d,%d,%lu,%d,%d,%lu", phase, (int)result, why,
             shot, player, link_up, (unsigned long)round_no);
}

void duelService(uint32_t now) {
    int fired = fpgaFirePending();      // reading clears them; events that
    int hit   = fpgaHitPending();       // don't matter in a state are dropped

    serviceSoundQueue();

    // Repeat LOST a few times, in case one Wi-Fi message is dropped
    if (lost_left > 0 && (now - t_lost_sent) >= LOST_SEND_GAP_MS) {
        sendMsg("LOST", (uint32_t)my_why);
        lost_left--;
        t_lost_sent = now;
    }

    // Leader: no ACK yet. Send START again (same round, new wait), or give up.
    if (leader && !acked && (state == ST_INTRO || state == ST_WAIT) &&
        (now - t_start_sent) >= DUEL_ACK_TIMEOUT_MS) {
        if (start_tries < DUEL_START_TRIES) {
            start_tries++;
            sendStart(now);
            round_no--;                 // the same round, restarted
            beginRound(now, start_wait);
        } else {
            noLink();
        }
        return;
    }

    switch (state) {
    case ST_IDLE:
        if (startPressed(now)) leaderStart(now);
        break;

    case ST_INTRO:
    case ST_WAIT:
        // Hits now are the other player misfiring: their LOST will follow.
        if (fired) { lose(now, WHY_EARLY); break; }

        if (imuPresent()) {
            int32_t swing = imuSwingTenths();
            if (swing > DUEL_SWING_DEG * 10) { lose(now, WHY_SWING); break; }
        }

        if (state == ST_INTRO) {
            if (!audioBusy()) {         // intro finished: start the wait
                state = ST_WAIT;
                char line[LCD_UI_LINE];
                roundLine(line, sizeof line);
                lcdUiShow(line, "Steady...");
                t_phase = now;          // after the LCD write: wait is exact
            }
        } else if ((now - t_phase) >= wait_ms) {
            audioPlay(draw_sound, DRAW_SOUND_LENGTH);
            t_draw = now;
            state = ST_DRAWN;
            lcdUiShow("** DRAW! **", "FIRE!");
        }
        break;

    case ST_DRAWN:
        if (hit) { lose(now, WHY_HIT); break; }
        if (fired) {
            t_fire     = now;
            shot_fired = 1;
            shot_elev  = imuElevationTenths();
            if (imuPresent() && (shot_elev < DUEL_AIM_MIN_DEG * 10 ||
                                 shot_elev > DUEL_AIM_MAX_DEG * 10)) {
                lose(now, WHY_AIM);
                break;
            }
            audioPlay(shot_sound, SHOT_SOUND_LENGTH);
            state = ST_SHOT;
        } else if ((now - t_draw) >= DUEL_SHOT_TIMEOUT_MS) {
            lose(now, WHY_SLOW);
        }
        break;

    case ST_SHOT:
        // Waiting for the other board's LOST or for its shot to hit us
        if (hit) { lose(now, WHY_HIT); break; }
        if ((now - t_draw) >= DUEL_SHOT_TIMEOUT_MS + 1000) noWinner(now, "Both missed");
        break;

    case ST_RESULT:
        if ((now - t_result) >= DUEL_RESULT_WINDOW_MS && lost_left == 0) {
            state  = ST_IDLE;
            leader = 0;
        }
        break;
    }
}
