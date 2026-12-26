/*
 * "Build Engine & Tools" Copyright (c) 1993-1997 Ken Silverman
 * Ken Silverman's official web site: "http://www.advsys.net/ken"
 * See the included license file "BUILDLIC.TXT" for license info.
 * This file IS NOT A PART OF Ken Silverman's original release
 */

#ifndef _INCLUDE_A_H_
#define _INCLUDE_A_H_

#include <inttypes.h>

//C++ linker friendly
#ifdef __cplusplus
    extern "C" {
#endif
    
        
extern uint8_t  *transluc;
        
        
extern uint8_t  *globalpalwritten;
extern int16_t  globalshiftval;
extern int32_t vplce[4], vince[4];
extern intptr_t bufplce[4];
extern uint8_t* palookupoffse[4];
        
void sethlinesizes(int32_t,int32_t,const uint8_t *);

void hlineasm4(int32_t,int32_t,uint32_t,uint32_t,uint8_t*);
void setuprhlineasm4(int32_t,int32_t,int32_t,const uint8_t*,int32_t,int32_t);
void rhlineasm4(int32_t,const uint8_t*,int32_t,uint32_t,uint32_t,uint8_t*);
void setuprmhlineasm4(int32_t,int32_t,int32_t, const uint8_t*,int32_t,int32_t);
void rmhlineasm4(int32_t, const uint8_t*,int32_t,int32_t,int32_t, uint8_t*);


void setBytesPerLine(int32_t);

int32_t prevlineasm1(int32_t,const uint8_t* palette ,int32_t,int32_t,const uint8_t  *,uint8_t  *);
int32_t vlineasm1(int32_t,const uint8_t*,int32_t,int32_t, const uint8_t  *,uint8_t*);

int32_t tvlineasm1(int32_t,const uint8_t  *,int32_t,int32_t,const uint8_t  *,uint8_t  * dest);
void setuptvlineasm2(int32_t, const uint8_t*, const uint8_t*);
void tvlineasm2(uint32_t,uint32_t,uintptr_t,uintptr_t,uint32_t,uintptr_t);
int32_t mvlineasm1(int32_t,const uint8_t*,int32_t,int32_t,const uint8_t* texture,uint8_t* dest);
void setupvlineasm(int32_t);
void vlineasm4(int32_t,uint8_t*);
void setupmvlineasm(int32_t);
void mvlineasm4(int32_t,uint8_t*);
void tsetupspritevline(const uint8_t *,int32_t,int32_t,int32_t,int32_t);
void DrawSpriteVerticalLine(int32_t,int32_t,uint32_t,const uint8_t* ,uint8_t*);
void mhline(uint8_t  *,int32_t,int32_t,int32_t,int32_t,uint8_t*);
void mhlineskipmodify(uint32_t,int32_t,int32_t,uint8_t*);
void msethlineshift(int32_t,int32_t);
void thline(uint8_t*,int32_t,int32_t,int32_t,int32_t,uint8_t *);
void thlineskipmodify(int32_t,uint32_t,uint32_t,int32_t,int32_t,uint8_t *);
void tsethlineshift(int32_t,int32_t);
#if defined(__m68k__) && !defined(DRAW_C)
/* The hottest loops in 68000 assembler (draw_030.S), and for a TT or a
   Falcon walls and slopes with their set-up (wall_030.S): the same pixels
   as the C, which -DDRAW_C builds instead, for comparison. */
#define DRAW_ASM 1

/* a sprite of rotatesprite's that is not turned */
struct d030_cols {
    const int16_t *um, *dm;	/* the first row a column may draw, and the
				   one after its last; */
    int32_t clip;		/* the bytes to the next column's */
    int32_t top, bottom;	/* the sprite's */
    int32_t bx, xv;		/* across the texels, 16.16: the place before
				   the first column's, and the step */
    int32_t v, yv;		/* down them, 8.24: at top, and the step */
    int32_t texrows;		/* the texels a column */
    const uint8_t *tex, *pal;
    uint8_t *dest;		/* the first column at top */
    int32_t bpl, cols;		/* the screen's bytes a row; the columns, at
				   least 1 */
    int32_t opaque;		/* texel 255 drawn too */
};
void d030_spritecols(struct d030_cols *c);

#ifdef M68K_020
/* columns of a wall, in the order wall_030.S has them */
struct d030_wall {
    const int16_t *uwal, *dwal;	/* the wall's top and bottom in each, */
    const int16_t *um, *dm;	/* what is left open there, */
    const int32_t *swal, *lwal;	/* its size and its texels' column */
    int32_t cols;		/* at least 1 */
    int32_t y0;			/* um's and dm's row 0 */
    int32_t xpan, width, rows;	/* the texture's, or with xnice width - 1 and
				   with ynice rows' power of two */
    int32_t xnice, ynice;
    const uint8_t *tex;
    int32_t yscale, zd, horiz, vis, shade, shademax;
    const uint8_t *pal;
    uint8_t *dest;		/* the first column's row 0 */
    int32_t bpl, shift;
    int32_t masked;		/* texel 255 left undrawn */
};
void d030_wallcols(struct d030_wall *w);
#endif
#endif

void setupslopevlin(int32_t,intptr_t,int32_t);
void slopevlin(intptr_t,uint32_t,intptr_t*,uint32_t,int32_t,int32_t,int32_t);
    
    
#define TRANS_NORMAL  0
#define TRANS_REVERSE 1
void settrans(int32_t type);





//FCS: In order to see how the engine renders different part of the screen you can set the following macros
//VISUALIZE RENDERER

#define RENDER_LIMIT_PIXELS 0 // tanguyf: pixelsAllowed causes too many subtle rendering bugs to be left on by default
#if RENDER_LIMIT_PIXELS
extern int64_t pixelsAllowed;
#endif

#define RENDER_DRAW_WALL_BORDERS 1
#define RENDER_DRAW_WALL_INSIDE 1
#define RENDER_DRAW_CEILING_AND_FLOOR 1
#define RENDER_DRAW_TOP_AND_BOTTOM_COLUMN 1
#define RENDER_SLOPPED_CEILING_AND_FLOOR 1

#if RENDER_DRAW_WALL_BORDERS && RENDER_DRAW_WALL_INSIDE && RENDER_DRAW_CEILING_AND_FLOOR  && RENDER_DRAW_TOP_AND_BOTTOM_COLUMN && RENDER_SLOPPED_CEILING_AND_FLOOR
   #define CLEAR_FRAMEBUFFER 0
#else
   #define CLEAR_FRAMEBUFFER 1
#endif
//END VISUALIZE RENDERER

    
//C++ 
#ifdef __cplusplus
    }
#endif

#endif
