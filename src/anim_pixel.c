/* 本文件由像素动画设计稿生成（41 个纯色像素动画，逐帧多色像素画，每格固定纯色、无渐变）。
 * 每个动画：若干帧 11×11 字符画（. 熄灭，其余为纯色色板字符），每帧停留相同毫秒数。
 * 色板全部落在 ws2812_set_capped 的亮度上限内（单色≤229、双色≤153、白≤63），不会再被截断偏色。 */
#include "anim_pixel.h"
#include "led_map.h"
#include "ws2812.h"

typedef struct {
    const char *const (*frames)[LED_GRID]; /* frames[帧号][行号]，每行 11 字符 */
    uint8_t  frame_count;
    uint16_t frame_ms;
} px_anim_t;

/* cat：2 帧 × 320 ms */
static const char *const PX_CAT[2][LED_GRID] = {
    {
        "...........",
        "..OO...OO..",
        ".OOOOOOOOO.",
        ".OOWOOOWOO.",
        ".OOWWPWWOO.",
        "...OWWWWO.O",
        "...OWWWWO.O",
        "...OWWWWOO.",
        "...OWWWWOO.",
        "...OO.OO...",
        "...........",
    },
    {
        "...........",
        "..OO...OO..",
        ".OOOOOOOOO.",
        ".OOOOOOOOO.",
        ".OOWWPWWOO.",
        "...OWWWWO..",
        "...OWWWWO..",
        "...OWWWWOO.",
        "...OWWWWOO.",
        "...OO.OO...",
        "...........",
    },
};

/* dog：2 帧 × 300 ms */
static const char *const PX_DOG[2][LED_GRID] = {
    {
        "...........",
        "..NN...NN..",
        ".NNNNNNNNN.",
        ".NNWNNNWNNN",
        ".NNWWNWWNNN",
        "...NTTTN..N",
        "...NTTTN...",
        "...NTTTN...",
        "...NTTTN...",
        "...NN.NN...",
        "...........",
    },
    {
        "...........",
        "..NN...NN..",
        ".NNNNNNNNN.",
        ".NNNNNNNNN.",
        ".NNWWNWWNN.",
        "...NTTTN..N",
        "...NTTTN..N",
        "...NTTTN..N",
        "...NTTTN...",
        "...NN.NN...",
        "...........",
    },
};

/* bird：2 帧 × 220 ms */
static const char *const PX_BIRD[2][LED_GRID] = {
    {
        "...........",
        "....YYY....",
        "...YYYYY...",
        "...YYYWY...",
        "..BYYYYYOO.",
        "..BBYYYYY..",
        "..YYYYYYY..",
        "..YYYYYYY..",
        "...YYYYY...",
        "...O...O...",
        "...........",
    },
    {
        "...........",
        "....YYY....",
        "...YYYYY...",
        "...YYYWY...",
        "...YYYYYOO.",
        "..YYYYYYY..",
        "..BBYYYYY..",
        "..BBYYYYY..",
        "...YYYYY...",
        "...O...O...",
        "...........",
    },
};

/* fish：2 帧 × 260 ms */
static const char *const PX_FISH[2][LED_GRID] = {
    {
        "...........",
        "........C..",
        "...........",
        "O...OOOO...",
        "OO.OOOOWO..",
        "OOOOOOOOOO.",
        "OO.OOOOOO..",
        "O...OOOO...",
        "...........",
        "...........",
        "...........",
    },
    {
        "...........",
        "........C..",
        "...........",
        "....OOOO...",
        "O..OOOOWO..",
        "OO.OOOOOOO.",
        "OOOOOOOOO..",
        "OO..OOOO...",
        "...........",
        "...........",
        "...........",
    },
};

/* crab：2 帧 × 320 ms */
static const char *const PX_CRAB[2][LED_GRID] = {
    {
        "...........",
        "..R.....R..",
        ".RR.....RR.",
        "..R.....R..",
        "..RRRRRRR..",
        ".RWWRRRWWR.",
        ".RRRRRRRRR.",
        "..RRRRRRR..",
        ".R.R.R.R.R.",
        "...........",
        "...........",
    },
    {
        "...........",
        "...........",
        ".RR.....RR.",
        ".RR.....RR.",
        "..RRRRRRR..",
        ".RWWRRRWWR.",
        ".RRRRRRRRR.",
        "..RRRRRRR..",
        ".R.R.R.R.R.",
        "...........",
        "...........",
    },
};

/* butterfly：3 帧 × 240 ms */
static const char *const PX_BUTTERFLY[3][LED_GRID] = {
    {
        "...........",
        "..PP...PP..",
        ".PPPPPPPPP.",
        ".PPYPPPYPP.",
        "..PPMMMPP..",
        "...PMMMP...",
        "..PPMMMPP..",
        ".PPYPPPYPP.",
        ".PPPPPPPPP.",
        "..PP...PP..",
        "...........",
    },
    {
        "...........",
        "...P...P...",
        "..PPP.PPP..",
        "..PPM.MPP..",
        "...PMMMP...",
        "...PMMMP...",
        "...PMMMP...",
        "..PPM.MPP..",
        "..PPP.PPP..",
        "...P...P...",
        "...........",
    },
    {
        "...........",
        "...........",
        "....P.P....",
        "....PMP....",
        "....PMP....",
        "...PMMMP...",
        "....PMP....",
        "....PMP....",
        "....P.P....",
        "...........",
        "...........",
    },
};

/* rabbit：2 帧 × 300 ms */
static const char *const PX_RABBIT[2][LED_GRID] = {
    {
        "...........",
        "..WW...WW..",
        "..WPW.WPW..",
        "..WWW.WWW..",
        ".WWWWWWWWW.",
        ".WWDWWWDWW.",
        ".WWWWPWWWW.",
        "..WWWWWWW..",
        "...WWWWW...",
        "..WW...WW..",
        "...........",
    },
    {
        "...........",
        "...........",
        "..WW...WW..",
        "..WPW.WPW..",
        ".WWWWWWWWW.",
        ".WWDWWWDWW.",
        ".WWWWPWWWW.",
        "..WWWWWWW..",
        "...WWWWW...",
        "..WW...WW..",
        "...........",
    },
};

/* frog：2 帧 × 320 ms */
static const char *const PX_FROG[2][LED_GRID] = {
    {
        "...........",
        "..GG...GG..",
        ".GGGGGGGGG.",
        ".GWWGGGWWG.",
        ".GWDGGGDWG.",
        "GGGGGGGGGGG",
        "GGGGGGGGGGG",
        ".GGGGGGGGG.",
        "..GGGGGGG..",
        "..GG...GG..",
        "...........",
    },
    {
        "...........",
        "...........",
        "..GG...GG..",
        ".GGGGGGGGG.",
        ".GGGGGGGGG.",
        "GGGGGGGGGGG",
        "GGGGGGGGGGG",
        ".GGGGGGGGG.",
        "..GGGGGGG..",
        "..GG...GG..",
        "...........",
    },
};

/* bee：2 帧 × 180 ms */
static const char *const PX_BEE[2][LED_GRID] = {
    {
        "...........",
        "..C.....C..",
        ".CCC...CCC.",
        "...YYYYY...",
        "..YYYYYYY..",
        "..YNYNYNY..",
        "..YYYYYYY..",
        "...YNYNY...",
        "....NNN....",
        "...........",
        "...........",
    },
    {
        "...........",
        "...........",
        "...........",
        "...YYYYY...",
        ".CCYYYYYCC.",
        ".CCYNYNYCC.",
        "..YYYYYYY..",
        "...YNYNY...",
        "....NNN....",
        "...........",
        "...........",
    },
};

/* penguin：2 帧 × 420 ms */
static const char *const PX_PENGUIN[2][LED_GRID] = {
    {
        "...........",
        "....BBB....",
        "...BBBBB...",
        "...BWWWB...",
        "...BWOWB...",
        "...BWWWB...",
        "..BBBBBBB..",
        "..BWWWWWB..",
        "..BWWWWWB..",
        "...BWWWB...",
        "...O...O...",
    },
    {
        "...........",
        "....BBB....",
        "...BBBBB...",
        "...BWWWB...",
        "...BWOWB...",
        "...BWWWB...",
        ".BBBBBBBBB.",
        ".BWWWWWWWB.",
        "..BWWWWWB..",
        "...BWWWB...",
        "...O...O...",
    },
};

/* octopus：2 帧 × 320 ms */
static const char *const PX_OCTOPUS[2][LED_GRID] = {
    {
        "...........",
        "...MMMMM...",
        "..MMMMMMM..",
        ".MMWMMMWMM.",
        ".MMMMMMMMM.",
        ".MMMMMMMMM.",
        ".M.M.M.M.M.",
        "..M.M.M.M..",
        ".M.M.M.M.M.",
        "...........",
        "...........",
    },
    {
        "...........",
        "...MMMMM...",
        "..MMMMMMM..",
        ".MMWMMMWMM.",
        ".MMMMMMMMM.",
        ".MMMMMMMMM.",
        "..M.M.M.M..",
        ".M.M.M.M.M.",
        "..M.M.M.M..",
        "...........",
        "...........",
    },
};

/* whale：2 帧 × 340 ms */
static const char *const PX_WHALE[2][LED_GRID] = {
    {
        "...........",
        "....C..C...",
        ".....C.....",
        "..BBBBBB...",
        ".BBWBBBBB.B",
        ".BBBBBBBBBB",
        ".BBBBBBBB.B",
        "..BBBBBB...",
        "...........",
        "...........",
        "...........",
    },
    {
        "...........",
        "........C..",
        "....C.C....",
        "..BBBBBB...",
        ".BBWBBBBB.B",
        ".BBBBBBBBBB",
        ".BBBBBBBB.B",
        "..BBBBBB...",
        "...........",
        "...........",
        "...........",
    },
};

/* sun：2 帧 × 420 ms */
static const char *const PX_SUN[2][LED_GRID] = {
    {
        ".....O.....",
        "...........",
        "....YYY....",
        "...YYYYY...",
        "..YYDYDYY..",
        "O.YYYYYYY.O",
        "..YYOOOYY..",
        "...YYYYY...",
        "....YYY....",
        ".....O.....",
        "...........",
    },
    {
        "...........",
        "...........",
        ".O..YYY..O.",
        "...YYYYY...",
        "..YYDYDYY..",
        "..YYYYYYY..",
        "..YYOOOYY..",
        "...YYYYY...",
        ".O..YYY..O.",
        "...........",
        "...........",
    },
};

/* storm：4 帧 × 240 ms */
static const char *const PX_STORM[4][LED_GRID] = {
    {
        "...........",
        "...WWWWW...",
        ".WWWWWWWWW.",
        ".WWDDDDDWW.",
        "..C..C..C..",
        "...........",
        "..C..C..C..",
        "...........",
        "...........",
        "...........",
        "...........",
    },
    {
        "...........",
        "...WWWWW...",
        ".WWWWWWWWW.",
        ".WWDDDDDWW.",
        "...........",
        "..C..C..C..",
        "...........",
        "..C..C..C..",
        "...........",
        "...........",
        "...........",
    },
    {
        "...........",
        "...WWWWW...",
        ".WWWWWWWWW.",
        ".WWDDDDDWW.",
        ".....YY....",
        "....YY.....",
        "...YY......",
        "....YY.....",
        "..C..C..C..",
        "..C..C..C..",
        "...........",
    },
    {
        "...........",
        "...WWWWW...",
        ".WWWWWWWWW.",
        ".WWDDDDDWW.",
        "...........",
        "..C..C..C..",
        "...........",
        "..C..C..C..",
        "...........",
        "...........",
        "...........",
    },
};

/* moon：6 帧 × 450 ms */
static const char *const PX_MOON[6][LED_GRID] = {
    {
        "...........",
        "....DDDD...",
        "...DDDDYY..",
        "..DDDDYYY..",
        "..DDDYYYY..",
        "..DDDYYYY..",
        "..DDDYYYY..",
        "..DDDDYYY..",
        "...DDDDYY..",
        "....DDDD...",
        "...........",
    },
    {
        "...........",
        "....DDDD...",
        "...DDDYYY..",
        "..DDDYYYY..",
        "..DDYYYYY..",
        "..DDYYYYY..",
        "..DDYYYYY..",
        "..DDDYYYY..",
        "...DDDYYY..",
        "....DDDD...",
        "...........",
    },
    {
        "...........",
        "....YYYY...",
        "...YYYYYY..",
        "..YYYYYYY..",
        "..YYYYYYY..",
        "..YYYYYYY..",
        "..YYYYYYY..",
        "..YYYYYYY..",
        "...YYYYYY..",
        "....YYYY...",
        "...........",
    },
    {
        "...........",
        "....DDDD...",
        "...YYYDDD..",
        "..YYYYDDD..",
        "..YYYYYDD..",
        "..YYYYYDD..",
        "..YYYYYDD..",
        "..YYYYDDD..",
        "...YYYDDD..",
        "....DDDD...",
        "...........",
    },
    {
        "...........",
        "....DDDD...",
        "...YYYDDD..",
        "..YYYDDDD..",
        "..YYYDDDD..",
        "..YYYDDDD..",
        "..YYYDDDD..",
        "..YYYDDDD..",
        "...YYYDDD..",
        "....DDDD...",
        "...........",
    },
    {
        "...........",
        "....DDDD...",
        "...DDDDYY..",
        "..DDDDYYY..",
        "..DDDYYYY..",
        "..DDDYYYY..",
        "..DDDYYYY..",
        "..DDDDYYY..",
        "...DDDDYY..",
        "....DDDD...",
        "...........",
    },
};

/* snowman：2 帧 × 360 ms */
static const char *const PX_SNOWMAN[2][LED_GRID] = {
    {
        "...........",
        "....DDD....",
        "...DDDDD...",
        "....WWW....",
        "...WWWWW...",
        "...WDWDW...",
        "...WWOWW...",
        "..RRRRRRR..",
        ".NWWWWWWWN.",
        "...WWWWW...",
        "...WWWWW...",
    },
    {
        "...........",
        "....DDD....",
        "...DDDDD...",
        "....WWW....",
        "...WWWWW...",
        "...WWWWW...",
        "...WWOWW...",
        "..RRRRRRR..",
        ".NWWWWWWWN.",
        "...WWWWW...",
        "...WWWWW...",
    },
};

/* flower：2 帧 × 300 ms */
static const char *const PX_FLOWER[2][LED_GRID] = {
    {
        "...........",
        "...R.R.R...",
        "..RRRRRRR..",
        "..RRYYYRR..",
        ".RRRYYYRRR.",
        "..RRYYYRR..",
        "...RRRRR...",
        "....ggg....",
        "..gg.g.gg..",
        ".....g.....",
        "...........",
    },
    {
        "...........",
        "...........",
        "....RRR....",
        "...RRRRR...",
        "...RYYYR...",
        "...RRRRR...",
        "....ggg....",
        "..gg.g.gg..",
        ".....g.....",
        "...........",
        "...........",
    },
};

/* mushroom：2 帧 × 300 ms */
static const char *const PX_MUSHROOM[2][LED_GRID] = {
    {
        "...........",
        "...RRRRR...",
        "..RRWRWRR..",
        ".RRRRRRRRR.",
        ".RRWRRRWRR.",
        "..RRRRRRR..",
        "....TTT....",
        "....TTT....",
        "....TTT....",
        "...TTTTT...",
        "...........",
    },
    {
        "...........",
        "...........",
        "..RRRRRRR..",
        ".RRWRWRWRR.",
        ".RRRRRRRRR.",
        ".RRWRRRWRR.",
        "...TTTTT...",
        "....TTT....",
        "....TTT....",
        "...TTTTT...",
        "...........",
    },
};

/* rocket：2 帧 × 150 ms */
static const char *const PX_ROCKET[2][LED_GRID] = {
    {
        ".....R.....",
        "....RRR....",
        "...WWWWW...",
        "...WWCWW...",
        "...WWWWW...",
        "..RWWWWWR..",
        "..RWWWWWR..",
        "..RRWWWRR..",
        "...OYYYO...",
        "....OYO....",
        ".....O.....",
    },
    {
        ".....R.....",
        "....RRR....",
        "...WWWWW...",
        "...WWCWW...",
        "...WWWWW...",
        "..RWWWWWR..",
        "..RWWWWWR..",
        "..RRWWWRR..",
        "...OYYYO...",
        "....OYO....",
        "...........",
    },
};

/* ufo：2 帧 × 260 ms */
static const char *const PX_UFO[2][LED_GRID] = {
    {
        "...........",
        "....CCC....",
        "...CCCCC...",
        ".DDDDDDDDD.",
        "DDYDDYDDYDD",
        "..DDDDDDD..",
        "...Y...Y...",
        "...........",
        "...........",
        "...........",
        "...........",
    },
    {
        "...........",
        "....CCC....",
        "...CCCCC...",
        ".DDDDDDDDD.",
        "DYDDYDDYDDY",
        "..DDDDDDD..",
        "..Y.....Y..",
        "...........",
        "...........",
        "...........",
        "...........",
    },
};

/* robot：2 帧 × 280 ms */
static const char *const PX_ROBOT[2][LED_GRID] = {
    {
        ".....R.....",
        ".....D.....",
        ".DDDDDDDDD.",
        ".DDCDDDCDD.",
        ".DDDDDDDDD.",
        ".DDWWWWWDD.",
        "..DDDDDDD..",
        ".DCDDDDDCD.",
        ".DDDDDDDDD.",
        "..DD...DD..",
        "...........",
    },
    {
        ".....Y.....",
        ".....D.....",
        ".DDDDDDDDD.",
        ".DDDDDDDDD.",
        ".DDDDDDDDD.",
        ".DDWWWWWDD.",
        "..DDDDDDD..",
        ".DCDDDDDCD.",
        ".DDDDDDDDD.",
        "..DD...DD..",
        "...........",
    },
};

/* ghost：2 帧 × 340 ms */
static const char *const PX_GHOST[2][LED_GRID] = {
    {
        "...........",
        "....WWW....",
        "...WWWWW...",
        "..WWWWWWW..",
        "..WCWWWCW..",
        "..WWWCWWW..",
        "..WWWWWWW..",
        "..WWWWWWW..",
        "..W.W.W.W..",
        "...........",
        "...........",
    },
    {
        "...........",
        "....WWW....",
        "...WWWWW...",
        "..WWWWWWW..",
        "..WCWWWCW..",
        "..WWWCWWW..",
        "..WWWWWWW..",
        "..W.W.W.W..",
        "...........",
        "...........",
        "...........",
    },
};

/* clock：4 帧 × 350 ms */
static const char *const PX_CLOCK[4][LED_GRID] = {
    {
        "...........",
        "...CCCCC...",
        ".CC..Y..CC.",
        ".C...R...C.",
        "C....R....C",
        "C.Y..Y..Y.C",
        "C.........C",
        "C.........C",
        ".C...Y...C.",
        "...CCCCC...",
        "...........",
    },
    {
        "...........",
        "...CCCCC...",
        ".CC..Y..CC.",
        ".C.......C.",
        "C.........C",
        "C.Y..YRRR.C",
        "C.........C",
        "C.........C",
        ".C...Y...C.",
        "...CCCCC...",
        "...........",
    },
    {
        "...........",
        "...CCCCC...",
        ".CC..Y..CC.",
        ".C.......C.",
        "C.........C",
        "C.Y..Y..Y.C",
        "C....R....C",
        "C....R....C",
        ".C...R...C.",
        "...CCCCC...",
        "...........",
    },
    {
        "...........",
        "...CCCCC...",
        ".CC..Y..CC.",
        ".C.......C.",
        "C.........C",
        "C.RRRY..Y.C",
        "C.........C",
        "C.........C",
        ".C...Y...C.",
        "...CCCCC...",
        "...........",
    },
};

/* hourglass：3 帧 × 320 ms */
static const char *const PX_HOURGLASS[3][LED_GRID] = {
    {
        "...........",
        "...........",
        "..CCCCCCC..",
        "..CYYYYYC..",
        "...CYYYC...",
        "....CYC....",
        "....C.C....",
        "...C...C...",
        "..C.....C..",
        "..CCCCCCC..",
        "...........",
    },
    {
        "...........",
        "...........",
        "..CCCCCCC..",
        "..C.....C..",
        "...CYYYC...",
        "....CYC....",
        "....CYC....",
        "...C.Y.C...",
        "..CYYYYYC..",
        "..CCCCCCC..",
        "...........",
    },
    {
        "...........",
        "...........",
        "..CCCCCCC..",
        "..C.....C..",
        "...C...C...",
        "....CYC....",
        "....CYC....",
        "...CYYYC...",
        "..CYYYYYC..",
        "..CCCCCCC..",
        "...........",
    },
};

/* battery：3 帧 × 300 ms */
static const char *const PX_BATTERY[3][LED_GRID] = {
    {
        "...........",
        "....CCC....",
        "...CCCCC...",
        "..CCCCCCC..",
        "..C.....C..",
        "..C.....C..",
        "..C.....C..",
        "..C.....C..",
        "..CGGGGGC..",
        "..CCCCCCC..",
        "...........",
    },
    {
        "...........",
        "....CCC....",
        "...CCCCC...",
        "..CCCCCCC..",
        "..C.....C..",
        "..C.....C..",
        "..CGGGGGC..",
        "..C.....C..",
        "..CGGGGGC..",
        "..CCCCCCC..",
        "...........",
    },
    {
        "...........",
        "....CCC....",
        "...CCCCC...",
        "..CCCCCCC..",
        "..CGGGGGC..",
        "..C.....C..",
        "..CGGGGGC..",
        "..C.....C..",
        "..CGGGGGC..",
        "..CCCCCCC..",
        "...........",
    },
};

/* gift：2 帧 × 320 ms */
static const char *const PX_GIFT[2][LED_GRID] = {
    {
        "...........",
        "..YY...YY..",
        "...YYYYY...",
        ".RRRRYRRRR.",
        ".RRRRYRRRR.",
        ".NNNNYNNNN.",
        ".RRRRYRRRR.",
        ".RRRRYRRRR.",
        ".RRRRYRRRR.",
        "..RRRRRRR..",
        "...........",
    },
    {
        "...........",
        "..OO...OO..",
        "...OOOOO...",
        ".RRRRYRRRR.",
        ".RRRRYRRRR.",
        ".NNNNYNNNN.",
        ".RRRRYRRRR.",
        ".RRRRYRRRR.",
        ".RRRRYRRRR.",
        "..RRRRRRR..",
        "...........",
    },
};

/* dice：6 帧 × 380 ms */
static const char *const PX_DICE[6][LED_GRID] = {
    {
        "...........",
        "...........",
        "..WWWWWWW..",
        "..WWWWWWW..",
        "..WWWWWWW..",
        "..WWRWWWW..",
        "..WWWWWWW..",
        "..WWWWWWW..",
        "..WWWWWWW..",
        "...........",
        "...........",
    },
    {
        "...........",
        "...........",
        "..WWWWWWW..",
        "..WRWWWWW..",
        "..WWWWWWW..",
        "..WWWWWWW..",
        "..WWWWWWW..",
        "..WWWWWWR..",
        "..WWWWWWW..",
        "...........",
        "...........",
    },
    {
        "...........",
        "...........",
        "..WWWWWWW..",
        "..WRWWWWW..",
        "..WWWWWWW..",
        "..WWRWWWW..",
        "..WWWWWWW..",
        "..WWWWWWR..",
        "..WWWWWWW..",
        "...........",
        "...........",
    },
    {
        "...........",
        "...........",
        "..WWWWWWW..",
        "..WRWWWWR..",
        "..WWWWWWW..",
        "..WWWWWWW..",
        "..WWWWWWW..",
        "..WRWWWWR..",
        "..WWWWWWW..",
        "...........",
        "...........",
    },
    {
        "...........",
        "...........",
        "..WWWWWWW..",
        "..WRWWWWR..",
        "..WWWWWWW..",
        "..WWRWWWW..",
        "..WWWWWWW..",
        "..WRWWWWR..",
        "..WWWWWWW..",
        "...........",
        "...........",
    },
    {
        "...........",
        "...........",
        "..WWWWWWW..",
        "..WRWWWWR..",
        "..WWWWWWW..",
        "..WRWWWRW..",
        "..WWWWWWW..",
        "..WRWWWWR..",
        "..WWWWWWW..",
        "...........",
        "...........",
    },
};

/* cake：2 帧 × 260 ms */
static const char *const PX_CAKE[2][LED_GRID] = {
    {
        "...........",
        ".....Y.....",
        "....OYO....",
        ".....R.....",
        ".....R.....",
        "..WWWWWWW..",
        "..WWWWWWW..",
        "..PPPPPPP..",
        "..PPPPPPP..",
        "..DDDDDDD..",
        "...........",
    },
    {
        "...........",
        "....OYO....",
        ".....Y.....",
        ".....R.....",
        ".....R.....",
        "..WWWWWWW..",
        "..WWWWWWW..",
        "..PPPPPPP..",
        "..PPPPPPP..",
        "..DDDDDDD..",
        "...........",
    },
};

/* coffee：2 帧 × 300 ms */
static const char *const PX_COFFEE[2][LED_GRID] = {
    {
        "...........",
        "..W...W....",
        "...W...W...",
        "..W...W....",
        "...........",
        "..WWWWWWW..",
        "..WNNNNNW.D",
        "..WNNNNNW.D",
        "...WWWWW.D.",
        "..DDDDDDD..",
        "...........",
    },
    {
        "...........",
        "...W...W...",
        "..W...W....",
        "...W...W...",
        "...........",
        "..WWWWWWW..",
        "..WNNNNNW.D",
        "..WNNNNNW.D",
        "...WWWWW.D.",
        "..DDDDDDD..",
        "...........",
    },
};

/* umbrella：2 帧 × 300 ms */
static const char *const PX_UMBRELLA[2][LED_GRID] = {
    {
        "...........",
        "....RRR....",
        "..RRRRRRR..",
        ".RRRRRRRRR.",
        "RRRRRRRRRRR",
        "R.R.R.R.R.R",
        ".....W.....",
        ".....W..C..",
        "..C..W.....",
        "....WW..C..",
        "....W......",
    },
    {
        "...........",
        "....RRR....",
        "..RRRRRRR..",
        ".RRRRRRRRR.",
        "RRRRRRRRRRR",
        "R.R.R.R.R.R",
        ".....W..C..",
        "..C..W.....",
        ".....W.....",
        "....WW..C..",
        "....W......",
    },
};

/* crown：2 帧 × 320 ms */
static const char *const PX_CROWN[2][LED_GRID] = {
    {
        "...........",
        "...........",
        "..Y..Y..Y..",
        "..YY.Y.YY..",
        "W.YYYYYYY..",
        "..YRYCYRY..",
        "..YYYYYYY.W",
        "..YYYYYYY..",
        "...........",
        "...........",
        "...........",
    },
    {
        "...........",
        "...........",
        "..Y..Y..Y..",
        "..YY.Y.YY..",
        "..YYYYYYY.W",
        "..YRYCYRY..",
        "W.YYYYYYY..",
        "..YYYYYYY..",
        "...........",
        "...........",
        "...........",
    },
};

/* diamond：2 帧 × 320 ms */
static const char *const PX_DIAMOND[2][LED_GRID] = {
    {
        "...........",
        "....CCC....",
        "...CCCCC...",
        "..CCWCCCC..",
        ".CCCCCCCCC.",
        "..CCBBBCC..",
        "...CBBBC...",
        "....CBC....",
        ".....C.....",
        "...........",
        "...........",
    },
    {
        "...........",
        "....CCC....",
        "...CCCCC...",
        "..CCCWCCC..",
        ".CCCCCCCCC.",
        "..CCBBBCC..",
        "...CBBBC...",
        "....CBC....",
        ".....C.....",
        "......W....",
        "...........",
    },
};

/* lightbulb：2 帧 × 300 ms */
static const char *const PX_LIGHTBULB[2][LED_GRID] = {
    {
        "...........",
        "....YYY....",
        ".O.YYYYY.O.",
        "..YYYYYYY..",
        "..YYYYYYY..",
        "..YYYYYYY..",
        "...YYYYY...",
        "....DDD....",
        "....DDD....",
        "....DDD....",
        "...........",
    },
    {
        "...........",
        "....YYY....",
        "...YYYYY...",
        "..YYYYYYY..",
        "O.YYYYYYY.O",
        "..YYYYYYY..",
        "...YYYYY...",
        "....DDD....",
        "....DDD....",
        "....DDD....",
        "...........",
    },
};

/* music：2 帧 × 200 ms */
static const char *const PX_MUSIC[2][LED_GRID] = {
    {
        "...........",
        "...........",
        "....MMMMM..",
        "....M...M..",
        "....M...M..",
        "....M...M..",
        "....M...M..",
        "..MMM..MMM.",
        "..MMM..MMM.",
        "...........",
        "...........",
    },
    {
        "...........",
        "....MMMMM..",
        "....M...M..",
        "....M...M..",
        "....M...M..",
        "....M...M..",
        "..MMM..MMM.",
        "..MMM..MMM.",
        "...........",
        "...........",
        "...........",
    },
};

/* pacman：3 帧 × 200 ms */
static const char *const PX_PACMAN[3][LED_GRID] = {
    {
        "...........",
        "....YYY....",
        "...YYYYY...",
        "..YYYYYYY..",
        ".YYYYYYYYY.",
        ".YYYYYYYYYR",
        ".YYYYYYYYY.",
        "..YYYYYYY..",
        "...YYYYY...",
        "....YYY....",
        "...........",
    },
    {
        "...........",
        "....YYY....",
        "...YYYYY...",
        "..YYYYYYY..",
        ".YYYYYYYYY.",
        ".YYYYYY...R",
        ".YYYYYYYYY.",
        "..YYYYYYY..",
        "...YYYYY...",
        "....YYY....",
        "...........",
    },
    {
        "...........",
        "....YYY....",
        "...YYYYY...",
        "..YYYYYYY..",
        ".YYYYYY....",
        ".YYYYY....R",
        ".YYYYYY....",
        "..YYYYYYY..",
        "...YYYYY...",
        "....YYY....",
        "...........",
    },
};

/* invader：2 帧 × 200 ms */
static const char *const PX_INVADER[2][LED_GRID] = {
    {
        "...........",
        "..C.....C..",
        "...C...C...",
        "..CCCCCCC..",
        ".CC.CCC.CC.",
        "CCCCCCCCCCC",
        "C.CCCCCCC.C",
        "C.C.....C.C",
        "...CC.CC...",
        "...........",
        "...........",
    },
    {
        "...........",
        "..C.....C..",
        ".C..C.C..C.",
        "C.CCCCCCC.C",
        "CCC.CCC.CCC",
        "CCCCCCCCCCC",
        ".CCCCCCCCC.",
        "..C.....C..",
        ".C.C...C.C.",
        "...........",
        "...........",
    },
};

/* tetris：4 帧 × 300 ms */
static const char *const PX_TETRIS[4][LED_GRID] = {
    {
        "...........",
        "...........",
        ".....C.....",
        ".....C.....",
        ".....C.....",
        ".....C.....",
        "...........",
        "RRYYC.CGGPP",
        ".GGPPRRYYC.",
        "..YYCCGGR..",
        "...........",
    },
    {
        "...........",
        "...........",
        "...........",
        ".....C.....",
        ".....C.....",
        ".....C.....",
        ".....C.....",
        "RRYYC.CGGPP",
        ".GGPPRRYYC.",
        "..YYCCGGR..",
        "...........",
    },
    {
        "...........",
        "...........",
        "...........",
        "...........",
        "...........",
        "...........",
        "...........",
        "RRYYCCCGGPP",
        ".GGPPRRYYC.",
        "..YYCCGGR..",
        "...........",
    },
    {
        "...........",
        "...........",
        "...........",
        "...........",
        "...........",
        "...........",
        "...........",
        "YYYYYYYYYYY",
        ".GGPPRRYYC.",
        "..YYCCGGR..",
        "...........",
    },
};

/* pong：2 帧 × 200 ms */
static const char *const PX_PONG[2][LED_GRID] = {
    {
        "...........",
        ".....D.....",
        "...Y.D.....",
        ".....D.....",
        "..C..D...C.",
        ".....D.....",
        "..C......C.",
        ".....D.....",
        "..C..D...C.",
        ".....D.....",
        "...........",
    },
    {
        "...........",
        ".....D.....",
        ".....D.....",
        ".....D.....",
        "..C..D...C.",
        ".....D...Y.",
        "..C......C.",
        ".....D.....",
        "..C..D...C.",
        ".....D.....",
        "...........",
    },
};

/* gamepad：2 帧 × 320 ms */
static const char *const PX_GAMEPAD[2][LED_GRID] = {
    {
        "...........",
        "...........",
        "..WWWWWWW..",
        ".WWCWWWRWW.",
        "WWCCCWWWYWW",
        ".WWCWWWGWW.",
        "..WW...WW..",
        "...........",
        "...........",
        "...........",
        "...........",
    },
    {
        "...........",
        "...........",
        "..WWWWWWW..",
        ".WWGWWWYWW.",
        "WWGGGWWWRWW",
        ".WWGWWWRWW.",
        "..WW...WW..",
        "...........",
        "...........",
        "...........",
        "...........",
    },
};

/* xmas_tree：2 帧 × 320 ms */
static const char *const PX_XMAS_TREE[2][LED_GRID] = {
    {
        "...........",
        ".....Y.....",
        "....GGG....",
        "...GGGGG...",
        "..GGRGGGG..",
        ".GGGGGGGGG.",
        ".GGYGGGRGG.",
        "...GGGGG...",
        "..GGGGGGG..",
        "..GRGGGYG..",
        "....NNN....",
    },
    {
        "...........",
        ".....Y.....",
        "....GGG....",
        "...GGGGG...",
        "..GGGYGGG..",
        ".GGGRGGGGG.",
        ".GGGGGGYGG.",
        "...GGGGG...",
        "..GGGGGGG..",
        "..GRGGGYG..",
        "....NNN....",
    },
};

/* lantern：2 帧 × 300 ms */
static const char *const PX_LANTERN[2][LED_GRID] = {
    {
        "...........",
        "....YYY....",
        "...YYYYY...",
        "..RRRRRRR..",
        ".RRYRRRYRR.",
        ".RRYRRRYRR.",
        ".RRYRRRYRR.",
        ".RRRRRRRRR.",
        "..RRRRRRR..",
        "...YYYYY...",
        ".....Y.....",
    },
    {
        "...........",
        "....YYY....",
        "...YYYYY...",
        "..RRRRRRR..",
        ".RRRYRYRRR.",
        ".RRRYRYRRR.",
        ".RRRYRYRRR.",
        ".RRRRRRRRR.",
        "..RRRRRRR..",
        "...YYYYY...",
        ".....Y.....",
    },
};

static const px_anim_t PX_ANIMS[ANIM_PIXEL_COUNT] = {
    { PX_CAT, 2, 320 },
    { PX_DOG, 2, 300 },
    { PX_BIRD, 2, 220 },
    { PX_FISH, 2, 260 },
    { PX_CRAB, 2, 320 },
    { PX_BUTTERFLY, 3, 240 },
    { PX_RABBIT, 2, 300 },
    { PX_FROG, 2, 320 },
    { PX_BEE, 2, 180 },
    { PX_PENGUIN, 2, 420 },
    { PX_OCTOPUS, 2, 320 },
    { PX_WHALE, 2, 340 },
    { PX_SUN, 2, 420 },
    { PX_STORM, 4, 240 },
    { PX_MOON, 6, 450 },
    { PX_SNOWMAN, 2, 360 },
    { PX_FLOWER, 2, 300 },
    { PX_MUSHROOM, 2, 300 },
    { PX_ROCKET, 2, 150 },
    { PX_UFO, 2, 260 },
    { PX_ROBOT, 2, 280 },
    { PX_GHOST, 2, 340 },
    { PX_CLOCK, 4, 350 },
    { PX_HOURGLASS, 3, 320 },
    { PX_BATTERY, 3, 300 },
    { PX_GIFT, 2, 320 },
    { PX_DICE, 6, 380 },
    { PX_CAKE, 2, 260 },
    { PX_COFFEE, 2, 300 },
    { PX_UMBRELLA, 2, 300 },
    { PX_CROWN, 2, 320 },
    { PX_DIAMOND, 2, 320 },
    { PX_LIGHTBULB, 2, 300 },
    { PX_MUSIC, 2, 200 },
    { PX_PACMAN, 3, 200 },
    { PX_INVADER, 2, 200 },
    { PX_TETRIS, 4, 300 },
    { PX_PONG, 2, 200 },
    { PX_GAMEPAD, 2, 320 },
    { PX_XMAS_TREE, 2, 320 },
    { PX_LANTERN, 2, 300 },
};

static void px_put(int idx, char c)
{
    switch (c) {
    case 'R': ws2812_set_capped(idx, 229, 0, 0, 255); break; /* 红 */
    case 'O': ws2812_set_capped(idx, 153, 85, 0, 255); break; /* 橙 */
    case 'Y': ws2812_set_capped(idx, 153, 153, 0, 255); break; /* 黄 */
    case 'G': ws2812_set_capped(idx, 0, 204, 0, 255); break; /* 绿 */
    case 'g': ws2812_set_capped(idx, 0, 102, 0, 255); break; /* 深绿 */
    case 'C': ws2812_set_capped(idx, 0, 153, 153, 255); break; /* 青 */
    case 'B': ws2812_set_capped(idx, 0, 51, 153, 255); break; /* 蓝 */
    case 'P': ws2812_set_capped(idx, 153, 51, 102, 255); break; /* 粉 */
    case 'M': ws2812_set_capped(idx, 102, 0, 153, 255); break; /* 紫 */
    case 'N': ws2812_set_capped(idx, 102, 51, 0, 255); break; /* 棕 */
    case 'T': ws2812_set_capped(idx, 153, 102, 0, 255); break; /* 浅棕 */
    case 'W': ws2812_set_capped(idx, 63, 63, 63, 255); break; /* 白 */
    case 'D': ws2812_set_capped(idx, 36, 36, 36, 255); break; /* 灰 */
    case '#': ws2812_set_capped(idx, 0, 153, 153, 255); break; /* 占位青（兼容设计稿） */
    default: break;
    }
}

uint8_t anim_pixel_count(void)
{
    return (uint8_t)ANIM_PIXEL_COUNT;
}

uint8_t anim_pixel_frame_count(int index)
{
    if (index < 0 || index >= ANIM_PIXEL_COUNT) return 0;
    return PX_ANIMS[index].frame_count;
}

uint16_t anim_pixel_frame_ms(int index)
{
    if (index < 0 || index >= ANIM_PIXEL_COUNT) return 0;
    return PX_ANIMS[index].frame_ms;
}

void anim_pixel_draw(int index, float t)
{
    if (index < 0 || index >= ANIM_PIXEL_COUNT) return;
    const px_anim_t *a = &PX_ANIMS[index];
    if (a->frame_count == 0 || a->frame_ms == 0) return;
    uint32_t ms = (t > 0.0f) ? (uint32_t)(t * 1000.0f) : 0u;
    uint32_t fi = (ms / (uint32_t)a->frame_ms) % (uint32_t)a->frame_count;
    const char *const *rows = a->frames[fi];
    for (int y = 0; y < LED_GRID; y++) {
        for (int x = 0; x < LED_GRID; x++) {
            char ch = rows[y][x];
            if (ch == '.' || ch == '\0') continue;
            int idx = led_map[y][x];
            if (idx < 0) continue;
            px_put(idx, ch);
        }
    }
}
