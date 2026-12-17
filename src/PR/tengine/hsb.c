// hsb.cpp

#include "stdafx.h"

#include "debug.h"

/////////////////////////////////////////////////////////////////////////////
// CParticleSettingsDlg dialog

void GetOffsetHue(signed char Offset,
						BYTE inR, BYTE inG, BYTE inB,
						BYTE *pOutR, BYTE *pOutG, BYTE *pOutB)
{
	int l, m, r,
		 or, og, ob,
		 oldMax, maxColor;

	if (Offset)
	{
		if (Offset < 0)
			m = max(0, ((int)Offset) + 85)*255/85;
		else
			m = max(0, 85 - ((int)Offset))*255/85;

		if (Offset < -85)
			l = (170 + ((int)Offset))*255/85;
		else
			l = max(0, -((int)Offset))*255/85;

		if (Offset > 85)
			r = (170 - ((int)Offset))*255/85;
		else
			r = max(0, ((int)Offset))*255/85;

		or = l*inB + m*inR + r*inG;
		og = l*inR + m*inG + r*inB;
		ob = l*inG + m*inB + r*inR;

		oldMax = max(inR, max(inG, inB));
		maxColor = max(or, max(og, ob));

		if (maxColor)
		{
			*pOutR = (BYTE) (or*oldMax/maxColor);
			*pOutG = (BYTE) (og*oldMax/maxColor);
			*pOutB = (BYTE) (ob*oldMax/maxColor);
		}
		else
		{
			*pOutR = inR;
			*pOutG = inG;
			*pOutB = inB;
		}
	}
	else
	{
		*pOutR = inR;
		*pOutG = inG;
		*pOutB = inB;

		return;
	}
}

void GetReducedSaturation(BYTE Reduce,
								  BYTE inR, BYTE inG, BYTE inB,
								  BYTE *pOutR, BYTE *pOutG, BYTE *pOutB)
{
	int	oldMax, onemr;

	if (Reduce)
	{
		onemr = 255 - Reduce;

		oldMax = max(inR, max(inG, inB));

		*pOutR = (inR*onemr + oldMax*Reduce)/255;
		*pOutG = (inG*onemr + oldMax*Reduce)/255;
		*pOutB = (inB*onemr + oldMax*Reduce)/255;
	}
	else
	{
		*pOutR = inR;
		*pOutG = inG;
		*pOutB = inB;

		return;
	}
}

void GetReducedBrightness(BYTE Reduce,
								  BYTE inR, BYTE inG, BYTE inB,
								  BYTE *pOutR, BYTE *pOutG, BYTE *pOutB)
{
	int	onemr;

	if (Reduce)
	{
		onemr = 255 - Reduce;

		*pOutR = inR*onemr/255;
		*pOutG = inG*onemr/255;
		*pOutB = inB*onemr/255;
	}
	else
	{
		*pOutR = inR;
		*pOutG = inG;
		*pOutB = inB;

		return;
	}
}

