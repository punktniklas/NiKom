#define CURRENT_USER    (&Servermem->userData[g_userDataSlot])
#define CUR_USER_UNREAD (&Servermem->unreadTexts[g_userDataSlot])
#define EFFECTIVE_USER \
  (inloggad == -1 || g_userDataSlot == -1 ? &g_preLoginUserData : CURRENT_USER)
