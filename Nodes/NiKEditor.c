#include "NiKomCompat.h"
#include <exec/types.h>
#include <exec/memory.h>
#include <dos/dos.h>
#include <proto/exec.h>
#ifdef HAVE_PROTO_ALIB_H
/* For NewList() */
# include <proto/alib.h>
#endif
#include <proto/dos.h>
#include <proto/intuition.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include "NiKomStr.h"
#include "Nodes.h"
#include "NiKomFuncs.h"
#include "NiKomLib.h"
#include "InfoFiles.h"
#include "Terminal.h"
#include "UserNotificationHooks.h"
#include "Logging.h"
#include "Languages.h"

#include "NiKEditor.h"

/*
 * Values for EditLine.lineBreak, which is used by the full screen editor and
 * tells how the line is connected to the next one. A paragraph is a sequence of
 * lines where all but the last one end with a soft line break, i.e. one created
 * by word wrapping.
 */
#define BREAK_HARD  0   /* Last line of the paragraph. Default (cleared memory) */
#define BREAK_SPACE 1   /* Wrapped at a space, which is not stored */
#define BREAK_WORD  2   /* Wrapped in the middle of a too long word */

#define WRAPWIDTH     (MAXFULLEDITTKN - 1)  /* Max length of a wrapped line */
#define LOADWRAPWIDTH 74  /* Max length of lines wrapped by the line editor */
#define REFLOWBUFSIZE 256 /* Must hold three full lines */

extern struct System *Servermem;
extern char inmat[], crashmail;
extern int rad,nu_skrivs,nodnr, inloggad, g_userDataSlot;
extern struct Library *FifoBase;

char yankbuffer[81],edxxcombuf[257];
int antkol=0,kolpos=0,edxxcommand=FALSE,edxxleft=0;

struct MinList edit_list;
struct EditLine *curline,*tmpline;

struct EditLine *allocEditLine(void);
void quote(struct EditContext *context);
int lineedit(struct EditContext *context);
int linegetline(char *str,char *wrap,int linenr);
void linerenumber(void);
void lineloadfile(char *filename);
void linedelline(char *arg);
int lineinsert(int before);
void lineread(void);
void lineflyttatext(char *vart, struct EditContext *context);
void linearende(char *newSubject, struct EditContext *context);
void lineaddera(char *vem, struct EditContext *context);
int linechange(int foorad);
int linedump(void);
void linequote(struct EditContext *context);
void linecrash(void);
int fulledit(struct EditContext *context);
void fullnormalchr(char tecken);
void fullbackspace(void);
void fulldelete(void);
void fulltab(void);
void fullctrla(void);
void fullctrle(void);
void fullctrlk(void);
void fullctrll(void);
void fullctrlx(void);
void fullctrly(void);
void fullleft(void);
void fullright(void);
void fullup(void);
void fulldown(void);
void fullreturn(void);
int doedkmd(struct EditContext *context);
void fulladdera(char *vem, struct EditContext *context);
void fullflyttatext(char *vart, struct EditContext *context);
void fullarende(char *newSubject, struct EditContext *context);
int fulldumpa(void);
int fullnewline(void);
void fullloadtext(char *filename);
void fulldisplaytext(void);
void fullquote(struct EditContext *context);
void fullcrash(void);
void reprintCurrentLine(void);
static struct EditLine *nextLine(struct EditLine *line);
static struct EditLine *prevLine(struct EditLine *line);
static void storeText(struct EditLine *line, char *text);
static void updateCurrentLine(char *text, int cursor);
static void reflow(struct EditLine *line, int cursorRow, char *buf, int cursor,
                   struct EditLine *joined);
static void insertText(char *str);
static void findSoftBreaks(void);

int edittext(struct EditContext *context) {
  int ret;
  freeeditlist();
  if(CURRENT_USER->flaggor & FULLSCREEN) {
    ret = fulledit(context);
  } else {
    ret = lineedit(context);
  }
  if(ret) {
    freeeditlist();
  }
  return ret;
}

struct EditLine *allocEditLine(void) {
  struct EditLine *el;
  if(!(el = (struct EditLine *)AllocMem(sizeof(struct EditLine),
                                        MEMF_CLEAR | MEMF_PUBLIC))) {
    LogEvent(SYSTEM_LOG, ERROR, "Couldn't allocate %d bytes.",
             sizeof(struct EditLine));
    DisplayInternalError();
  }
  return el;
}

void quote(struct EditContext *context) {
  struct Mote *conf;
  struct FidoText *ft;
  struct Node *line;
  char filename[10],fullpath[100];

  if((conf = getmotpek(context->replyingInConfId)) == NULL) {
    return;
  }

  sprintf(filename, "%ld.msg", context->replyingToText - conf->renumber_offset);
  strcpy(fullpath, conf->dir);
  AddPart(fullpath, filename, 99);
  ft = ReadFidoTextTags(fullpath,
                        RFT_NoKludges,TRUE,
                        RFT_NoSeenBy, TRUE,
                        RFT_Quote, TRUE,
                        RFT_LineLen, 75,
                        TAG_DONE);
  if(!ft) {
    return;
  }
  while((line = RemHead((struct List *)&ft->text))) {
    AddTail((struct List *)&edit_list, line);
  }
  FreeFidoText(ft);
}

int lineedit(struct EditContext *context) {
  int currow, getret;
  struct EditLine *el;
  char letmp[81], wrap[81];

  NewList((struct List *)&edit_list);
  if(!(CURRENT_USER->flaggor & INGENHELP)) {
    SendStringNoBrk("%s\n\r", CATSTR(MSG_EDIT_LINE_HELP1));
    SendStringNoBrk("%s\n\n\r", CATSTR(MSG_EDIT_LINE_HELP2));
  }
  if(context != NULL && context->fileName != NULL) {
    lineloadfile(context->fileName);
    linerenumber();
  }
  letmp[0] = 0;
  for(;;) {
    wrap[0] = 0;
    el= (struct EditLine *)edit_list.mlh_TailPred;
    if(el->line_node.mln_Pred) {
      currow = el->number+1;
    } else {
      currow = 1;
    }
    getret = linegetline(letmp, wrap, currow);
    switch(getret) {
    case 0:
    case 3:
      if(letmp[0] == '!' && getret == 0) {
        letmp[0] = 0;
        if(letmp[1] == 'r' || letmp[1] == 'R') linedelline(hittaefter(&letmp[1]));
        else if(letmp[1] == 'i' || letmp[1] == 'I') {
          if(lineinsert(atoi(hittaefter(&letmp[1])))) return 1;
        }
        else if(letmp[1] == 'l' || letmp[1] == 'L') lineread();
        else if(letmp[1] == 'h' || letmp[1] == 'H') lineread();
        else if(letmp[1] == 'b' || letmp[1] == 'B') return 2;
        else if(letmp[1] == 'k' || letmp[1] == 'K') return 2;
        else if(letmp[1] == 's' || letmp[1] == 'S') return 0;
        else if(letmp[1] == 'f' || letmp[1] == 'F') {
          lineflyttatext(hittaefter(&letmp[1]), context);
        } else if(letmp[1] == 'a' || letmp[1] == 'A') {
          lineaddera(hittaefter(&letmp[1]), context);
        } else if(letmp[1] == 'ä' || letmp[1] == 'Ä') {
          if(letmp[2] == 'n' || letmp[2] == 'N') {
            if(linechange(atoi(hittaefter(&letmp[1])))) return 1;
          } else if(letmp[2]=='r' || letmp[2]=='R') {
            linearende(hittaefter(&letmp[1]), context);
          }
        }
        else if(letmp[1] == 'd' || letmp[1] == 'D') linedump();
        else if(letmp[1] == 'c' || letmp[1] == 'C') {
          if(letmp[2] == 'i' || letmp[2] == 'I') linequote(context);
          else if(letmp[2] == 'r' || letmp[2] == 'R') linecrash();
        }
        else if(letmp[1] == '?') SendInfoFile("EditorHelp.txt", 0);
      } else {
        if(!(el=allocEditLine())) {
          return 0;
        }
        strcpy(el->text,letmp);
        el->number=currow++;
        AddTail((struct List *)&edit_list,(struct Node *)el);
        strcpy(letmp,wrap);
        if(getret == 3) {
          return 0;
        }
      }
      break;
      
    case 1 :
      return 1;
    case 2 :
      if(currow>1) {
        el=(struct EditLine *)RemTail((struct List *)&edit_list);
        strcpy(letmp,el->text);
        FreeMem(el,sizeof(struct EditLine));
        currow--;
      }
      break;
    }
  }
}

int linegetline(char *str, char *wrap, int linenr) {
  int col = strlen(str), cnt, i, ch;
  SendStringNoBrk("\r%2d: %s", linenr, str);
  while(col < 75) {
    ch = GetChar();
    if(ch == GETCHAR_LOGOUT) {
      return 1;
    }
    if((ch > 31 && ch < 128) || (ch > 159 && ch <= 255)) {
      str[col++] = ch;
      str[col] = 0;
      eka(ch);
    } else if(ch == GETCHAR_RETURN) {
      SendStringNoBrk("\n");
      return 0;
    } else if(ch == GETCHAR_BACKSPACE) {
      if(col == 0) {
        return 2;
      } else {
        str[--col] = 0;
        SendStringNoBrk("\b \b");
      }
    } else if(ch == '\t' && col < 66) {
      cnt = 8 - (col % 8);
      for(i = 0; i < cnt; i++) {
        str[col++] = ' ';
        eka(' ');
      }
    } else if(ch == 26) { // Ctrl-Z
      if(col != 0) {
        SendStringNoBrk("\r\n");
      }
      SendStringNoBrk("%s\r\n\n", CATSTR(MSG_EDIT_LINE_SAVING));
      return 3;
    }
  }
  if(!wrap) {
    return 0;
  }
  cnt = col + 1;
  while(str[--cnt] != 32 && cnt > 0);
  if(cnt > 0) {
    str[cnt] = 0;
    strcpy(wrap, &str[cnt + 1]);
    for(i = cnt + 1; i < 75; i++) {
      SendStringNoBrk("\b \b");
    }
  } else {
    wrap[0] = str[74];
    str[74] = 0;
    wrap[1] = 0;
    SendStringNoBrk("\b \b");
  }
  SendStringNoBrk("\n\r");
  return 0;
}

void linerenumber(void) {
  struct EditLine *el;
  int x = 1;
  ITER_EL(el, edit_list, line_node, struct EditLine *) {
    el->number=x++;
  }
}

void lineloadfile(char *filename) {
  FILE *fp;
  struct EditLine *el;
  char loadbuff[81];
  if(!(fp = fopen(filename, "r"))) {
    return;
  }
  while(fgets(loadbuff, 77, fp)) {
    loadbuff[strlen(loadbuff) - 1] = 0;
    if(!(el = allocEditLine())) {
      fclose(fp);
      return;
    }
    strcpy(el->text, loadbuff);
    AddTail((struct List *)&edit_list, (struct Node *)el);
  }
  fclose(fp);
}

void linedelline(char *arg) {
  struct EditLine *el;
  int line = atoi(arg);
  ITER_EL(el, edit_list, line_node, struct EditLine *) {
    if(el->number == line) {
      Remove((struct Node *)el);
      FreeMem(el, sizeof(struct EditLine));
      linerenumber();
      break;
    }
  }
}

int lineinsert(int before) {
  struct EditLine *el, *ela;
  int getret, highline;
  char instmp[81] = "";

  el=(struct EditLine *)edit_list.mlh_TailPred;
  if(el->line_node.mln_Pred) {
    highline=el->number+1;
  } else {
    SendStringNoBrk("\n\rFinns ingen rad att infoga framför.\n\r");
    return 0;
  }
  if(before < 1 || before > highline) {
    SendStringNoBrk("\n\rFinns ingen sådan rad!\n\r");
    return 0;
  }
  getret = linegetline(instmp, NULL, before);
  if(getret == 1) {
    return 1;
  }
  ITER_EL(el, edit_list, line_node, struct EditLine *) {
    if(el->number==before) {
      break;
    }
  }
  el = (struct EditLine *)el->line_node.mln_Pred;
  if(!(ela = allocEditLine())) {
    return 0;
  }
  strcpy(ela->text, instmp);
  Insert((struct List *)&edit_list, (struct Node *)ela, (struct Node *)el);
  linerenumber();
  return 0;
}

void lineread(void) {
  struct EditLine *el;
  int x=1;
  SendStringNoBrk("\n\n\r");
  ITER_EL(el, edit_list, line_node, struct EditLine *) {
    SendStringNoBrk("%2d: %s\n\r", x++, el->text);
  }
}

void lineflyttatext(char *vart, struct EditContext *context) {
  int confId;
  if(nu_skrivs!=TEXT) {
    SendStringNoBrk("\r\nDu kan bara flytta texter, inte brev!\r\n");
    return;
  }
  if((confId=parsemot(vart))==-1) {
    SendStringNoBrk("\r\nFinns inget sådant möte!\r\n");
    return;
  }
  if(confId==-3) {
    SendStringNoBrk("\r\nSkriv : !flytta <mötesnamn>\r\n");
    return;
  }
  if(!MayWriteConf(confId, inloggad, CURRENT_USER)
     || !MayReplyConf(confId, inloggad, CURRENT_USER)) {
    SendStringNoBrk("\n\rDu har ingen rätt att flytta texten till det mötet.\n\r");
    return;
  }
  *context->confId = confId;
  SendStringNoBrk("\r\nFlyttar texten till mötet %s.\r\n", getmotnamn(confId));
}

void linearende(char *newSubject, struct EditContext *context) {
  if(context == NULL || context->subject == NULL) {
    SendStringNoBrk("\n\rKan inte ändra ärendet!\n\r");
    return;
  }
  if(!newSubject[0]) {
    SendStringNoBrk("\r\nSkriv: !ärende <nytt ärende>\r\n");
    return;
  }
  strncpy(context->subject, newSubject, context->subjectMaxLen);
}

int ismotthere(int mot,char *motstr) {
  while(motstr[0]) {
    if(atoi(motstr) == mot) {
      return 1;
    }
    motstr=hittaefter(motstr);
  }
  return 0;
}


void lineaddera(char *vem, struct EditContext *context) {
  int userId;
  char nrbuf[10];
  if(nu_skrivs != BREV) {
    SendStringNoBrk("\n\rDu kan bara addera personer till brev!\n\r");
    return;
  }
  if((userId = parsenamn(vem)) == -1) {
    SendStringNoBrk("\n\rFinns ingen sådan användare!\n\r");
    return;
  }
  if(userId == -3) {
    SendStringNoBrk("\n\rSkriv: !Addera <användare>\n\r");
    return;
  }
  if(ismotthere(userId, context->mailRecipients)) {
    SendStringNoBrk("\n\rAnvändaren är redan mottagare av brevet!\n\r");
    return;
  }
  sprintf(nrbuf, " %d", userId);
  if(strlen(nrbuf) + strlen(context->mailRecipients) > 98) {
    SendStringNoBrk("\n\rKan inte addera flera användare!\n\r");
    return;
  }
  strcat(context->mailRecipients, nrbuf);
  SendStringNoBrk("\n\rAdderar %s\n\r", getusername(userId));
}

int linechange(int line) {
  struct EditLine *el, *chel = NULL;
  int buffercnt = 0, col = 0, ch;
  char chgbuffer[80];

  ITER_EL(el, edit_list, line_node, struct EditLine *) {
    if(el->number == line) {
      chel = el;
      break;
    }
  }
  if(chel == NULL) {
    SendStringNoBrk("\n\rRaden finns inte!\n\r");
    return 0;
  }
  strcpy(chgbuffer, chel->text);
  SendStringNoBrk("\r\n%2d: ",line);
  for(;;) {
    ch = GetChar();
    if(ch == GETCHAR_LOGOUT) {
      return 1;
    }
    if((ch > 31 && ch < 128) || (ch > 159 && ch <= 255)) {
      if(col < 75) {
        chel->text[col++] = ch;
        chel->text[col] = 0;
        eka(ch);
      } else {
        eka('\a');
      }
    } else if(ch == GETCHAR_RETURN) {
      break;
    } else if(ch == GETCHAR_BACKSPACE) {
      if(col == 0) {
        eka('\a');
      } else {
        chel->text[--col] = 0;
        SendStringNoBrk("\b \b");
      }
    } else if(ch == 6) { // Ctrl-F
      if(col < 75 && chgbuffer[buffercnt]) {
        eka(chgbuffer[buffercnt]);
        chel->text[col++] = chgbuffer[buffercnt++];
        chel->text[col] = 0;
      } else {
        eka('\a');
      }
    } else if(ch == 18) { // Ctrl-R
      while(col<75 && chgbuffer[buffercnt]) {
        eka(chgbuffer[buffercnt]);
        chel->text[col++] = chgbuffer[buffercnt++];
      }
      chel->text[col] = 0;
    }
  }
  SendStringNoBrk("\n");
  return 0;
}

int linedump(void) {
  int ch, col=0;
  struct EditLine *el;
  if(!(el = allocEditLine())) {
    return 0;
  }
  AddTail((struct List *)&edit_list, (struct Node *)el);
  while((ch = GetChar()) != 3) {
    if(ch == GETCHAR_LOGOUT) {
      return 1;
    }
    if(ch > 0 && IsPrintableCharacter(ch)) {
      el->text[col++] = ch;
      if(col > 75) {
        col = 0;
        if(!(el = allocEditLine())) {
          return 0;
        }
        AddTail((struct List *)&edit_list, (struct Node *)el);
      }
    } else if(ch == GETCHAR_RETURN) {
      col = 0;
      if(!(el = allocEditLine())) {
        return 0;
      }
      AddTail((struct List *)&edit_list, (struct Node *)el);
    }
  }
  linerenumber();
  return 0;
}

void linequote(struct EditContext *context) {
  if(context->replyingToText == 0) {
    SendStringNoBrk("\n\rCan't quote.\n\r");
    return;
  }
  quote(context);
  linerenumber();
}

void linecrash(void) {
  if(nu_skrivs != BREV_FIDO) {
    SendStringNoBrk("\n\rEndast Fido-brev kan skickas som crashmail.\n\r");
    return;
  }
  if(CURRENT_USER->status < Servermem->cfg->fidoConfig.crashstatus) {
    SendStringNoBrk("\n\rDu har inte rätt att skicka crashmail.\n\r");
    return;
  }
  crashmail = TRUE;
  SendStringNoBrk("\n\rBrevet skickas som crashmail.\n\r");
}

/*********** Fullskärmseditorn **************/

int fulledit(struct EditContext *context) {
  int ch;
  NewList((struct List *)&edit_list);
  yankbuffer[0] = 0;
  if(!(CURRENT_USER->flaggor & INGENHELP)) {
    SendStringNoBrk("\r\n%s\n\r", CATSTR(MSG_EDIT_FULL_HELP1));
    SendStringNoBrk("%s\n\n\r", CATSTR(MSG_EDIT_FULL_HELP2));
  }
  if(!(curline = allocEditLine())) {
    return 2;
  }
  AddTail((struct List *)&edit_list, (struct Node *)curline);
  antkol = kolpos = 0;
  if(context != NULL && context->fileName != NULL) {
    fullloadtext(context->fileName);
    fulldisplaytext();
  }
  for(;;) {
    ch = GetChar();
    if(ch == GETCHAR_LOGOUT) {
      return 1;
    }
    if(ch > 0 && IsPrintableCharacter(ch)) {
      fullnormalchr(ch);
    }
    else if(ch == GETCHAR_BACKSPACE) fullbackspace();
    else if(ch == GETCHAR_DELETE) fulldelete();
    else if(ch == '\t' && kolpos < 66) fulltab();
    else if(ch == GETCHAR_RETURN) fullreturn();
    else if(ch == 17) { if(doedkmd(context)) return 1; }
    else if(ch == GETCHAR_SOL) fullctrla();
    else if(ch == GETCHAR_EOL) fullctrle();
    else if(ch == GETCHAR_LEFT) fullleft();
    else if(ch == GETCHAR_RIGHT) fullright();
    else if(ch == GETCHAR_UP) fullup();
    else if(ch == GETCHAR_DOWN) fulldown();
    else if(ch == 11) fullctrlk();
    else if(ch == 12) fullctrll();
    else if(ch == 18) fullquote(context);
    else if(ch == GETCHAR_DELETELINE) fullctrlx();
    else if(ch == 25) fullctrly();
    else if(ch == 26) {
      SendStringNoBrk("\r\n\n%s\r\n", CATSTR(MSG_EDIT_FULL_SAVING));
      return 0;
    } else if(ch == 3) {
      SendStringNoBrk("\r\n\n%s\r\n", CATSTR(MSG_EDIT_FULL_THROWING));
      return 2;
    }
  }
}

static struct EditLine *nextLine(struct EditLine *line) {
  struct EditLine *next = (struct EditLine *)line->line_node.mln_Succ;
  return next->line_node.mln_Succ ? next : NULL;
}

static struct EditLine *prevLine(struct EditLine *line) {
  struct EditLine *prev = (struct EditLine *)line->line_node.mln_Pred;
  return prev->line_node.mln_Pred ? prev : NULL;
}

/* The rest of the buffer is cleared, so text can be appended without NUL. */
static void storeText(struct EditLine *line, char *text) {
  strncpy(line->text, text, sizeof(line->text) - 1);
}

/*
 * Screen updates during a reflow. Rows are relative to the first line being
 * reflowed. Rows that must be outside of the screen are not drawn since it's
 * not possible to move the cursor back from them.
 */
static int paintRow, paintDone;

static int isRowVisible(int row) {
  return row < (CURRENT_USER->rader > 0 ? CURRENT_USER->rader : 24);
}

static void moveToRow(int row) {
  if(row < paintRow) {
    SendStringNoBrk("\x1b\x5b%d\x41", paintRow - row);
    paintRow = row;
  }
  while(paintRow < row) {
    SendStringNoBrk("\n");
    paintRow++;
  }
}

static void moveToColumn(int col) {
  if(col) {
    SendStringNoBrk("\r\x1b\x5b%d\x43", col);
  } else {
    eka('\r');
  }
}

static void insertRow(int row) {
  if(isRowVisible(row)) {
    moveToRow(row);
    SendStringNoBrk("\x1b\x5b\x4c");
    paintDone = TRUE;
  }
}

static void deleteRow(int row) {
  if(isRowVisible(row)) {
    moveToRow(row);
    SendStringNoBrk("\x1b\x5b\x4d");
    paintDone = TRUE;
  }
}

/*
 * Changes the text of a line and updates the screen. If onlyChanges is set
 * the part in the beginning of the line that is unchanged is not redrawn.
 * Returns whether the text was changed.
 */
static int changeLine(struct EditLine *line, int row, char *text,
                      int onlyChanges) {
  int col = 0;
  if(strcmp(line->text, text) == 0) {
    return FALSE;
  }
  if(isRowVisible(row)) {
    if(onlyChanges) {
      while(text[col] && text[col] == line->text[col]) {
        col++;
      }
    }
    moveToRow(row);
    moveToColumn(col);
    SendStringNoBrk("%s\x1b\x5b\x4b", &text[col]);
    paintDone = TRUE;
  }
  storeText(line, text);
  return TRUE;
}

/*
 * Finds where to wrap a text that is longer than WRAPWIDTH. Returns the length
 * of the first line and sets breakType to the kind of line break needed.
 */
static int findWrap(char *text, char *breakType) {
  int len;
  for(len = WRAPWIDTH; len > 0; len--) {
    if(text[len] == ' ') {
      *breakType = BREAK_SPACE;
      return len;
    }
  }
  *breakType = BREAK_WORD;
  return WRAPWIDTH;
}

/*
 * Rewraps a paragraph from the given line and down, until a line that isn't
 * affected is found. Words are pushed down if a line is too long and pulled
 * up if there is room for them. Updates the screen, curline, kolpos and
 * antkol.
 *
 * line      - The line to start at.
 * cursorRow - The row where the cursor is on the screen, relative to line. It
 *             must be in column kolpos.
 * buf       - The new text for the line, at least REFLOWBUFSIZE bytes. Will be
 *             overwritten.
 * cursor    - The wanted position of the cursor, as an offset in buf.
 * joined    - If not NULL, the line after line, whose text is already included
 *             in buf.
 */
static void reflow(struct EditLine *line, int cursorRow, char *buf, int cursor,
                   struct EditLine *joined) {
  struct EditLine *spare, *next;
  int row = 0, newCursorRow = -1, oldKolpos = kolpos, len, ownLen, restStart,
    changed, cursorLineDrawn = FALSE;
  char breakType, oldBreak, saved;

  /* Allocated in advance so that running out of memory doesn't lose text. */
  if(!(spare = allocEditLine())) {
    return;
  }
  paintRow = cursorRow;
  paintDone = FALSE;

  for(;;) {
    ownLen = -1;
    len = strlen(buf);
    if(joined == NULL && len <= WRAPWIDTH && line->lineBreak != BREAK_HARD
       && (joined = nextLine(line)) != NULL) {
      ownLen = len;
      if(line->lineBreak == BREAK_SPACE) {
        strcat(buf, " ");
      }
      strcat(buf, joined->text);
      len = strlen(buf);
    }

    if(len <= WRAPWIDTH) {
      if(joined == NULL) {
        break;
      }
      /* Everything on the next line fits on this one. */
      line->lineBreak = joined->lineBreak;
      deleteRow(row + 1);
      Remove((struct Node *)joined);
      FreeMem(joined, sizeof(struct EditLine));
      joined = NULL;
      continue;
    }

    len = findWrap(buf, &breakType);
    if(len == ownLen && breakType == line->lineBreak) {
      /* Nothing fits from the next line, so the rest is unaffected. */
      buf[len] = 0;
      break;
    }

    restStart = breakType == BREAK_SPACE ? len + 1 : len;
    oldBreak = line->lineBreak;
    next = joined;
    if(next == NULL) {
      if(oldBreak != BREAK_HARD && strlen(&buf[restStart]) <= WRAPWIDTH) {
        next = nextLine(line);
      }
      if(next != NULL) {
        if(oldBreak == BREAK_SPACE) {
          strcat(buf, " ");
        }
        strcat(buf, next->text);
      } else {
        next = spare != NULL ? spare : allocEditLine();
        spare = NULL;
        if(next == NULL) {
          buf[len] = 0;
          if(cursor > len) {
            cursor = len;
          }
          break;
        }
        next->lineBreak = oldBreak;
        Insert((struct List *)&edit_list, (struct Node *)next,
               (struct Node *)line);
        insertRow(row + 1);
      }
    }
    line->lineBreak = breakType;
    if(newCursorRow == -1) {
      if(cursor <= len) {
        curline = line;
        kolpos = cursor;
        newCursorRow = row;
      } else {
        cursor -= restStart;
      }
    }
    saved = buf[len];
    buf[len] = 0;
    changed = changeLine(line, row, buf, row == 0 && cursorRow == 0);
    buf[len] = saved;
    if(row == newCursorRow) {
      cursorLineDrawn = changed;
    }
    memmove(buf, &buf[restStart], strlen(&buf[restStart]) + 1);
    line = next;
    joined = NULL;
    row++;
  }

  changed = changeLine(line, row, buf, row == 0 && cursorRow == 0);
  if(newCursorRow == -1) {
    curline = line;
    kolpos = cursor;
    newCursorRow = row;
    cursorLineDrawn = changed;
  }
  antkol = strlen(curline->text);
  if(paintDone || newCursorRow != cursorRow || kolpos != oldKolpos) {
    moveToRow(newCursorRow);
    if((newCursorRow != 0 || cursorRow != 0) && !cursorLineDrawn) {
      /* The line may have been outside of the screen until now, or the row may
         be another one than expected if the line above was outside of it. */
      SendStringNoBrk("\r%s\x1b\x5b\x4b", curline->text);
    }
    moveToColumn(kolpos);
  }
  if(spare != NULL) {
    FreeMem(spare, sizeof(struct EditLine));
  }
}

/*
 * Gives the current line a new text, of any length up to two full lines, and
 * rewraps the paragraph. If the first word now fits on the line above it is
 * moved there.
 */
static void updateCurrentLine(char *text, int cursor) {
  struct EditLine *prev = prevLine(curline);
  char buf[REFLOWBUFSIZE];
  int start;

  if(prev != NULL && prev->lineBreak != BREAK_HARD) {
    strcpy(buf, prev->text);
    if(prev->lineBreak == BREAK_SPACE) {
      strcat(buf, " ");
    }
    start = strlen(buf);
    if(start + strcspn(text, " ") <= WRAPWIDTH) {
      strcat(buf, text);
      reflow(prev, 1, buf, start + cursor, curline);
      return;
    }
  }
  strcpy(buf, text);
  reflow(curline, 0, buf, cursor, NULL);
}

/*
 * Inserts a string (at most one line) at the cursor and moves the cursor to
 * the end of it.
 */
static void insertText(char *str) {
  char buf[REFLOWBUFSIZE];
  int len = strlen(str);

  memcpy(buf, curline->text, kolpos);
  strcpy(&buf[kolpos], str);
  strcat(buf, &curline->text[kolpos]);
  if(antkol + len <= WRAPWIDTH) {
    if(kolpos != antkol) {
      SendStringNoBrk("\x1b\x5b%d\x40", len);
    }
    SendStringNoBrk("%s", str);
    storeText(curline, buf);
    kolpos += len;
    antkol += len;
    updateCurrentLine(buf, kolpos);
  } else {
    updateCurrentLine(buf, kolpos + len);
  }
}

void fullnormalchr(char ch) {
  char str[2];
  str[0] = ch;
  str[1] = 0;
  insertText(str);
}

void fullbackspace(void) {
  struct EditLine *prevline = prevLine(curline);
  char buf[REFLOWBUFSIZE];
  int len;

  if(kolpos) {
    SendStringNoBrk("\x1b\x5b\x44\x1b\x5b\x50");
    memmove(&curline->text[kolpos - 1], &curline->text[kolpos], antkol - kolpos + 1);
    kolpos--;
    antkol--;
    strcpy(buf, curline->text);
    updateCurrentLine(buf, kolpos);
  } else if(prevline != NULL) {
    /* Removes the line break, or the space it replaced. If the line was
       wrapped inside a word there is neither, so remove a character. */
    strcpy(buf, prevline->text);
    len = strlen(buf);
    if(prevline->lineBreak == BREAK_WORD && len > 0) {
      len--;
    }
    strcpy(&buf[len], curline->text);
    reflow(prevline, 1, buf, len, curline);
  }
}

void fulldelete(void) {
  struct EditLine *succline = nextLine(curline);
  char buf[REFLOWBUFSIZE];

  if(kolpos != antkol) {
    SendStringNoBrk("\x1b\x5b\x50");
    memmove(&curline->text[kolpos], &curline->text[kolpos + 1], antkol - kolpos);
    antkol--;
    strcpy(buf, curline->text);
    updateCurrentLine(buf, kolpos);
  } else if(succline != NULL) {
    /* See fullbackspace() */
    strcpy(buf, curline->text);
    if(curline->lineBreak == BREAK_WORD && succline->text[0]) {
      strcat(buf, &succline->text[1]);
    } else {
      strcat(buf, succline->text);
    }
    reflow(curline, 0, buf, kolpos, succline);
  }
}

void fulltab(void) {
  insertText(&"        "[kolpos % 8]);
}

void fullctrla(void) {
  kolpos=0;
  eka('\r');
}

void fullctrle(void) {
  int oldpos = kolpos, move;
  kolpos = strlen(curline->text);
  move = kolpos - oldpos;
  if(move) {
    SendStringNoBrk("\x1b\x5b%d\x43", move);
  }
}

void fullctrlk(void) {
  char buf[REFLOWBUFSIZE];

  if(antkol != kolpos) {
    SendStringNoBrk("\x1b\x5b\x4b");
    strcpy(yankbuffer, &curline->text[kolpos]);
    memset(&curline->text[kolpos], 0, 80 - kolpos);
    antkol = kolpos;
    if(curline->lineBreak == BREAK_SPACE
       && (kolpos == 0 || curline->text[kolpos - 1] == ' ')) {
      /* Avoid an extra space when words are pulled up from the next line. */
      curline->lineBreak = BREAK_WORD;
    }
    strcpy(buf, curline->text);
    updateCurrentLine(buf, kolpos);
  } else {
    fulldelete();
  }
}

void fullctrll(void) {
  struct EditLine *prevline = (struct EditLine *)curline->line_node.mln_Pred,
    *succline = (struct EditLine *)curline->line_node.mln_Succ;
  eka('\f');
  SendStringNoBrk("%s\n\r", prevline->text);
  SendStringNoBrk("%s\n\r", curline->text);
  SendStringNoBrk("%s\x1b\x5b\x41\r\x1b\x5b%d\x43", succline->text,kolpos);
}

void fullctrlx(void) {
  struct EditLine *succline = (struct EditLine *)curline->line_node.mln_Succ,
    *prevline = prevLine(curline);
  /* Keep what is left of the paragraph together, but don't rewrap it since
     that could move the cursor away from the line after the deleted one. */
  if(prevline != NULL && prevline->lineBreak != BREAK_HARD
     && (curline->lineBreak == BREAK_HARD || prevline->lineBreak == BREAK_WORD)) {
    prevline->lineBreak = curline->lineBreak;
  }
  if(succline->line_node.mln_Succ != NULL) {
    Remove((struct Node *)curline);
    strcpy(yankbuffer, curline->text);
    FreeMem(curline, sizeof(struct EditLine));
    SendStringNoBrk("\x1b\x5b\x4d");
    curline = succline;
    antkol = strlen(curline->text);
    kolpos = 0;
    eka('\r');
  } else {
    strcpy(yankbuffer, curline->text);
    memset(curline->text, 0, 80);
    antkol = kolpos = 0;
    SendStringNoBrk("\r\x1b\x5b\x4b");
  }
}

void fullctrly(void) {
  if(yankbuffer[0]) {
    insertText(yankbuffer);
  }
}

void fullleft(void) {
  struct EditLine *prevline = (struct EditLine *)curline->line_node.mln_Pred;
  
  if(kolpos) {
    SendStringNoBrk("\x1b\x5b\x44");
    kolpos--;
  } else if(prevline->line_node.mln_Pred) {
    SendStringNoBrk("\x1b\x5b\x41");
    curline = prevline;
    SendStringNoBrk("\r%s\x1b\x5b\x4b", curline->text);
    kolpos = strlen(curline->text);
    if(kolpos) {
      SendStringNoBrk("\r\x1b\x5b%d\x43", kolpos);
    } else {
      eka('\r');
    }
    antkol = strlen(curline->text);
  }
}

void fullright(void) {
  struct EditLine *succline=(struct EditLine *)curline->line_node.mln_Succ;

  if(kolpos < antkol) {
    SendStringNoBrk("\x1b\x5b\x43");
    kolpos++;
  } else if(succline->line_node.mln_Succ) {
    curline = succline;
    SendStringNoBrk("\n\r%s\x1b\x5b\x4b", curline->text);
    kolpos = 0;
    eka('\r');
    antkol = strlen(curline->text);
  }
}  

void fullup(void) {
  struct EditLine *prevline=(struct EditLine *)curline->line_node.mln_Pred;

  if(prevline->line_node.mln_Pred == NULL) {
    return;
  }

  SendStringNoBrk("\x1b\x5b\x41");
  curline = prevline;
  SendStringNoBrk("\r%s\x1b\x5b\x4b", curline->text);
  if(kolpos>strlen(curline->text)) {
    kolpos = strlen(curline->text);
  }
  antkol = strlen(curline->text);
  if(kolpos) {
    SendStringNoBrk("\r\x1b\x5b%d\x43", kolpos);
  } else {
    eka('\r');
  }
}

void fulldown(void) {
  struct EditLine *succline=(struct EditLine *)curline->line_node.mln_Succ;

  if(succline->line_node.mln_Succ == NULL) {
    return;
  }

  curline = succline;
  SendStringNoBrk("\n\r%s\x1b\x5b\x4b", curline->text);
  if(kolpos>strlen(curline->text)) {
    kolpos=strlen(curline->text);
  }
  antkol = strlen(curline->text);
  if(kolpos) {
    SendStringNoBrk("\r\x1b\x5b%d\x43", kolpos);
  } else {
    eka('\r');
  }
}

void fullreturn(void) {
  char buf[REFLOWBUFSIZE];

  if(!(tmpline = allocEditLine())) {
    return;
  }
  if(kolpos == 0 && prevLine(curline) != NULL) {
    prevLine(curline)->lineBreak = BREAK_HARD;
  }
  if(kolpos != antkol) {
    tmpline->lineBreak = curline->lineBreak;
  }
  curline->lineBreak = BREAK_HARD;
  if(kolpos == antkol) {
    SendStringNoBrk("\n");
    Insert((struct List *)&edit_list, (struct Node *)tmpline, (struct Node *)curline);
    curline = tmpline;
    SendStringNoBrk("\x1b\x5b\x4c\r");
    antkol = kolpos = 0;
  } else {
    SendStringNoBrk("\x1b\x5b\x4b\n");
    Insert((struct List *)&edit_list, (struct Node *)tmpline, (struct Node *)curline);
    strcpy(tmpline->text, &curline->text[kolpos]);
    memset(&curline->text[kolpos], 0, 80 - kolpos);
    kolpos = 0;
    curline = tmpline;
    antkol = strlen(curline->text);
    SendStringNoBrk("\x1b\x5b\x4c\r%s\r", curline->text);
    strcpy(buf, curline->text);
    updateCurrentLine(buf, 0);
  }
}

int doedkmd(struct EditContext *context) {
  SendStringNoBrk("\r\x1b\x5b\x4b\x1b\x5b\x31\x6d Kommando: ");
  if(GetString(45, NULL)) return 1;
  if(inmat[0]=='f' || inmat[0]=='F') fullflyttatext(hittaefter(inmat), context);
  else if(inmat[0]=='a' || inmat[0]=='A') fulladdera(hittaefter(inmat), context);
  else if(inmat[0]=='d' || inmat[0]=='D') { if(fulldumpa()) return 1; }
  else if(inmat[0]=='ä' || inmat[0]=='Ä') fullarende(hittaefter(inmat), context);
  else if(inmat[0]=='c' || inmat[0]=='C') fullcrash();
  else if(inmat[0]=='?' || inmat[0]=='h' || inmat[0]=='H') {
    SendStringNoBrk("\rCtrl-Z=Spara, Ctrl-C=Avbryt, 'Info Full' för mer hjälp. <RETURN>");
    GetChar();
  } else {
    SendStringNoBrk("\rFelaktigt kommando! <RETURN>");
    GetChar();
  }
  reprintCurrentLine();
  return 0;
}

void reprintCurrentLine(void) {
  SendStringNoBrk("\r\x1b\x5b\x4b\x1b\x5b\x30\x6d");
  SendStringNoBrk("\r%s", curline->text);
  if(kolpos) {
    SendStringNoBrk("\r\x1b\x5b%d\x43", kolpos);
  } else {
    eka('\r');
  }
}

void fulladdera(char *userName, struct EditContext *context) {
  int userId;
  char nrbuf[10];
  if(nu_skrivs != BREV) {
    SendStringNoBrk("\rDu kan bara addera personer till brev! <RETURN>");
    GetChar();
    return;
  }
  if((userId = parsenamn(userName)) == -1) {
    SendStringNoBrk("\rFinns ingen sådan användare! <RETURN>");
    GetChar();
    return;
  }
  if(userId == -3) {
    SendStringNoBrk("\rSkriv: Addera <användare> <RETURN>");
    GetChar();
    return;
  }
  if(ismotthere(userId, context->mailRecipients)) {
    SendStringNoBrk("\rAnvändaren är redan mottagare av brevet! <RETURN>");
    GetChar();
    return;
  }
  sprintf(nrbuf, " %d", userId);
  if(strlen(nrbuf) + strlen(context->mailRecipients) > 98) {
    SendStringNoBrk("\rKan inte addera flera användare! <RETURN>");
    GetChar();
    return;
  }
  strcat(context->mailRecipients, nrbuf);
  SendStringNoBrk("\rAdderar %s <RETURN>", getusername(userId));
  GetChar();
}

void fullflyttatext(char *confName, struct EditContext *context) {
  int confId;
  if(nu_skrivs != TEXT) {
    SendStringNoBrk("\rDu kan bara flytta texter i möten! <RETURN>");
    GetChar();
    return;
  }
  if((confId=parsemot(confName))==-1) {
    SendStringNoBrk("\rFinns inget sådant möte! <RETURN>");
    GetChar();
    return;
  }
  if(confId==-3) {
    SendStringNoBrk("\rSkriv : flytta <mötesnamn> <RETURN>");
    GetChar();
    return;
  }
  if(!MayWriteConf(confId, inloggad, CURRENT_USER)
     || !MayReplyConf(confId, inloggad, CURRENT_USER)) {
    SendStringNoBrk("\rDu har ingen rätt att flytta texten till det mötet. <RETURN>");
    return;
  }
  *context->confId = confId;
  SendStringNoBrk("\rFlyttar texten till mötet %s. <RETURN>", getmotnamn(confId));
  GetChar();
}

void fullarende(char *newSubject, struct EditContext *context) {
  if(context == NULL || context->subject == NULL) {
    SendStringNoBrk("\rKan inte ändra ärende! <RETURN>");
    GetChar();
    return;
  }
  if(!newSubject[0]) {
    SendStringNoBrk("\rSkriv: Ärende <nytt ärende>  <RETURN>");
    GetChar();
    return;
  }
  strncpy(context->subject, newSubject, context->subjectMaxLen);
}

int fulldumpa(void) {
  int ch, col=0;
  if(antkol && fullnewline()) {
    return 0;
  }
  SendStringNoBrk("\r\n\x1b\x5b\x4b\x1b\x5b\x31\x6d Ok, tar emot text utan eko. "
                  "Tryck Ctrl-C för att återgå.\r\n");
  while((ch = GetChar()) != 3) {
    if(ch == GETCHAR_LOGOUT) {
      return 1;
    }
    if(ch > 0 && IsPrintableCharacter(ch)) {
      curline->text[col++] = ch;
      if(col > MAXFULLEDITTKN - 1) {
        col=0;
        if(fullnewline()) {
          return 0;
        }
      }
    } else if(ch == GETCHAR_RETURN) {
      col=0;
      if(fullnewline()) {
        return 0;
      }
    }
  }
  SendStringNoBrk("\r\x1b\x5b\x4b\x1b\x5b\x30\x6d");
  if(fullnewline()) {
    return 0;
  }
  antkol = kolpos = 0;
  return 0;
}

int fullnewline(void) {
  if(!(tmpline = allocEditLine())) {
    return 1;
  }
  curline->lineBreak = BREAK_HARD;
  Insert((struct List *)&edit_list, (struct Node *)tmpline, (struct Node *)curline);
  curline = tmpline;
  return 0;
}

void fullloadtext(char *filename) {
  FILE *fp;
  if(!(fp = fopen(filename, "r"))) {
    return;
  }
  while(fgets(curline->text, MAXFULLEDITTKN + 1, fp)) {
    if(strlen(curline->text) > MAXFULLEDITTKN) {
      curline->text[strlen(curline->text)-1]=0;
    } else {
      if(curline->text[strlen(curline->text)-1] == '\n')
        curline->text[strlen(curline->text)-1] = 0;
    }
    if(fullnewline()) {
      break;
    }
  }
  fclose(fp);
  findSoftBreaks();
}

static int isQuotedLine(char *text) {
  int i;
  for(i = 0; i < 6 && text[i]; i++) {
    if(text[i] == '>') {
      return TRUE;
    }
  }
  return FALSE;
}

/*
 * The kind of line breaks is not saved with a text. When loading one a break is
 * assumed to come from word wrapping if the first word on the next line would
 * not have fit on the line.
 */
static void findSoftBreaks(void) {
  struct EditLine *el, *next;
  ITER_EL(el, edit_list, line_node, struct EditLine *) {
    next = nextLine(el);
    if(next != NULL && el->text[0] && next->text[0] && next->text[0] != ' '
       && !isQuotedLine(el->text) && !isQuotedLine(next->text)
       && strlen(el->text) + 1 + strcspn(next->text, " ") > LOADWRAPWIDTH) {
      el->lineBreak = BREAK_SPACE;
    }
  }
}

void fulldisplaytext(void) {
  struct EditLine *el;

  ITER_EL(el, edit_list, line_node, struct EditLine *) {
    SendStringNoBrk("\r\n%s", el->text);
  }
  eka('\r');
  curline = (struct EditLine *)edit_list.mlh_TailPred;
  antkol = strlen(curline->text);
  kolpos = 0;
}

void fullquote(struct EditContext *context) {
  if(context->replyingToText == 0) {
    SendStringNoBrk("\rCan't quote.  <RETURN>");
    GetChar();
    reprintCurrentLine();
    return;
  }
  SendStringNoBrk("\r\x1b\x5b\x4a");
  quote(context);
  fulldisplaytext();
}

void fullcrash(void) {
  if(nu_skrivs != BREV_FIDO) {
    SendStringNoBrk("\rEndast Fido-brev kan skickas som crashmail. <RETURN>");
    GetChar();
    return;
  }
  if(CURRENT_USER->status < Servermem->cfg->fidoConfig.crashstatus) {
    SendStringNoBrk("\rDu har inte rätt att skicka crashmail. <RETURN>");
    GetChar();
    return;
  }
  crashmail = TRUE;
  SendStringNoBrk("\rBrevet skickas som crashmail. <RETURN>");
  GetChar();
}
