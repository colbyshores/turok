// scaling.h

#define  SCALING_MAX_VISIBLE_DISTANCE     100.0f
#define  SCALING_FAR_CLIP                 1024.0f

#define	SCALING_NEAR_CLIP						(((int)SCALING_FAR_CLIP) >> 6)

#define  SCALING_FACTOR                   (SCALING_FAR_CLIP/SCALING_MAX_VISIBLE_DISTANCE)
#define	SCALING_SIMPLE_OBJECT_SCALE		0.35f
#define	SCALING_PLAYERWEAPON_SCALE			0.03f

#define	DEFAULT_FOG_THICKNESS				0.8f
#define	DEFAULT_FIELD_OF_VIEW				47.5f
#define	FIELD_OF_VIEW_ANGLE(fov, aspect)	((fov)*(aspect))

#define	SCALING_MAX_DIST(farClip,fov)		(farClip/cos((fov)*(3.14159265358979323846f/180.0f)/2.0f))




