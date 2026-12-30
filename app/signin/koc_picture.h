/* The game's own video settings, written before it first starts: how the picture should be. */
#ifndef KOC_PICTURE_H
#define KOC_PICTURE_H
typedef enum { KOC_PICTURE_FPS, KOC_PICTURE_PERFORMANCE, KOC_PICTURE_QUALITY, KOC_PICTURES } KocPicture;
/* folder: the title's data. Has the game settings of its own already? */
int koc_picture_there(const char *folder);
/* Replaces them. 0, or -1 when they can't be written. */
int koc_picture_set(const char *folder, KocPicture picture);
#endif
