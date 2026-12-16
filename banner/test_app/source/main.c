#include <3ds.h>
#include <stdio.h>

/* Hello-world carrier for testing the animated HOME Menu banner on hardware without touching the
 * Turok install (banner/README.md). The banner is in this title's ExeFS; the app itself does nothing. */
int main(void)
{
	gfxInitDefault();
	consoleInit(GFX_TOP, NULL);
	printf("\x1b[10;6HTurok animated banner test\n");
	printf("\x1b[12;4HThe banner plays on the HOME Menu\n");
	printf("\x1b[13;4Hwhen this title is selected.\n");
	printf("\x1b[29;10HPress START to exit\n");
	while (aptMainLoop())
	{
		hidScanInput();
		if (hidKeysDown() & KEY_START) break;
		gfxFlushBuffers();
		gfxSwapBuffers();
		gspWaitForVBlank();
	}
	gfxExit();
	return 0;
}
