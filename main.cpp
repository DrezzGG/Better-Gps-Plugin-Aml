#include <mod/amlmod.h>
#include <mod/logger.h>
#include <mod/config.h>

#ifdef AML32
    #include "GTASA_STRUCTS.h"
    #include "AArch64_ModHelper/Thumbv7_ASMHelper.h"
    using namespace ThumbV7;
#else
    #include "GTASA_STRUCTS_210.h"
    #include "AArch64_ModHelper/ARMv8_ASMHelper.h"
    using namespace ARMv8;
#endif

#define MAX_NODE_POINTS         50000

#define GPS_LINE_R              235
#define GPS_LINE_G              212
#define GPS_LINE_B              0
#define GPS_LINE_A              255

MYMODCFG(net.dk22pac.rusjj.gps, GTA:SA GPS, 1.5.3, DK22Pac & JuniorDjjr & juicermv & RusJJ)
NEEDGAME(com.rockstargames.gtasa)

CVector2D g_vecUnderRadar(0.0, -1.05); // 0
CVector2D g_vecAboveRadar(0.0, 1.05); // 1
CVector2D g_vecLeftRadar(-1.05, 0.0); // 2
CVector2D g_vecRightRadar(1.05, 0.0); // 3
eFontAlignment g_nTextAlignment;

// Patched
CNodeAddress aNodesToBeCleared_NEW[MAX_NODE_POINTS];

// Savings
uintptr_t pGTASA;
void* hGTASA;
CNodeAddress resultNodes[MAX_NODE_POINTS];
CVector2D nodePoints[MAX_NODE_POINTS];
RwOpenGLVertex lineVerts[MAX_NODE_POINTS * 2] {0};
float gpsDistance;
CVector2D gpsDistanceTextPos;
CRect emptyRect, radarRect;
unsigned int gpsLineColor = RWRGBALONG(GPS_LINE_R, GPS_LINE_G, GPS_LINE_B, GPS_LINE_A);
unsigned int maxLoadedPathNodes;
float lineWidth = 3.5f, textOffset, textScale, flMenuMapScaling;
CVector2D vecTextOffset;
tRadarTrace* pRedMarkerBlip;
float NearScreenZ_Cache = -1;
float RecipNearClip_Cache = -1;

// Config
ConfigEntry* pCfgClosestMaxGPSDistance;
ConfigEntry* pCfgGPSMaxPathNodesLoaded;
ConfigEntry* pCfgGPSLineColorRGB;
ConfigEntry* pCfgGPSDrawDistance;
ConfigEntry* pCfgGPSDrawDistancePosition;
ConfigEntry* pCfgGPSDrawDistanceTextScale;
ConfigEntry* pCfgGPSDrawDistanceTextOffset;
ConfigEntry* pCfgGPSTextAlignment;
bool bAllowBMX, bAllowBoat, bAllowMission, bImperialUnits, bRespectLanesDirection, bDisableFarFromRoadText;

// Game Vars
RsGlobalType* RsGlobal;
tRadarTrace* pRadarTrace;
MobileMenu* gMobileMenu;
CPathFind* ThePaths;
ScriptHandle TargetBlip {0};
unsigned int g_SelectedPOIHandle = 0;
static CVector2D g_MapTouchStart[4];
static bool g_MapTouchTracking[4] = {false, false, false, false};
float* NearScreenZ;
float* RecipNearClip;
bool *m_UserPause, *m_CodePause;
CWidget** aWidgets;
CPickup* aPickUps;
uint32_t *m_snTimeInMilliseconds, *m_snPreviousTimeInMilliseconds;
bool *ExtraPathsNeeded;
CVector *ExtraPathPos;
uint8_t *ToBeStreamed;

// Game Funcs
CPlayerPed* (*FindPlayerPed)(int);
CVector& (*FindPlayerCoors)(CVector*, int);
float (*FindGroundZForCoord)(float, float);
int (*DoPathSearch)(CPathFind*, unsigned char, CVector, CNodeAddress, CVector, CNodeAddress*, short*, int, float*, float, CNodeAddress*, float, bool, CNodeAddress, bool, bool);
void (*TransformRadarPointToRealWorldSpace)(CVector2D& out, CVector2D const& in);
void (*TransformRealWorldPointToRadarSpace)(CVector2D& out, CVector2D const& in);
void (*TransformRadarPointToScreenSpace)(CVector2D& out, CVector2D const& in);
void (*LimitRadarPoint)(CVector2D& in);
void (*LimitToMap)(float*, float*);
void (*RwRenderStateSet)(RwRenderState, void*);
void (*RwIm2DRenderPrimitive)(RwPrimitiveType, RwOpenGLVertex*, int);
void (*SetScissorRect)(CRect&);
void (*ClearRadarBlip)(uint32_t);
bool (*IsOnAMission)();
CPed* (*GetPoolPed)(int);
CVehicle* (*GetPoolVeh)(int);
CObject* (*GetPoolObj)(int);
void (*RequestModel)(int, int);
void (*RemoveModel)(int);
void (*LoadAllRequestedModels)(bool);
void (*MarkRegionsForCoors)(CPathFind*, CVector, float);
void (*RequestCollision)(CVector*, int);

void (*FontSetOrientation)(unsigned char);
void (*FontSetColor)(CRGBA*);
void (*FontSetBackground)(unsigned char, unsigned char);
void (*FontSetWrapx)(float);
void (*FontSetStyle)(unsigned char);
void (*FontSetScale)(float);
void (*FontSetProportional)(unsigned char);
void (*FontSetDropShadowPosition)(char);
void (*FontSetEdge)(char);
void (*FontSetDropColor)(CRGBA*);
void (*FontPrintString)(float, float, unsigned short*);
void (*AsciiToGxtChar)(const char* txt, unsigned short* ret);
void (*RenderFontBuffer)(void);



inline bool IsRadarVisible()
{
    CWidget* radar = aWidgets[161];
    return (radar != NULL && radar->enabled);
}
inline uint8_t GetRadarVisibility()
{
    CWidget* radar = aWidgets[161];
    return (radar) ? radar->color.a : 0;
}
inline bool IsGamePaused() { return *m_CodePause || *m_UserPause; };
inline bool IsRGBValue(int value) { return value >= 0 && value <= 255; }
void InitializeConfigValues()
{
    textOffset = (8.0f * (float)RsGlobal->maximumHeight) / 448.0f;
    textScale = (0.4f * ((float)RsGlobal->maximumWidth) / 640.0f) * pCfgGPSDrawDistanceTextScale->GetFloat();
    flMenuMapScaling = (float)RsGlobal->maximumHeight / 448.0f;

    if(sscanf(pCfgGPSDrawDistanceTextOffset->GetString(), "%f %f", &vecTextOffset.x, &vecTextOffset.y) != 2)
    {
        vecTextOffset.x = vecTextOffset.y = 0;
    }
}

RwUInt32 GetTraceColor(eBlipColour clr, bool friendly = false)
{
    switch(clr)
    {
        case BLIP_COLOUR_RED:
            return RWRGBALONG(127,   0,   0, 255);
        case BLIP_COLOUR_GREEN:
            return RWRGBALONG(  0, 127,   0, 255);
        case BLIP_COLOUR_BLUE:
            return RWRGBALONG(  0,   0, 127, 255);
        case BLIP_COLOUR_WHITE:
            return RWRGBALONG(127, 127, 127, 255);
        case BLIP_COLOUR_YELLOW:
            return RWRGBALONG(200, 200,   0, 255);
        case BLIP_COLOUR_PURPLE:
            return RWRGBALONG(127,   0, 127, 255);
        case BLIP_COLOUR_CYAN:
            return RWRGBALONG(  0, 127, 127, 255);
        case BLIP_COLOUR_THREAT:
            return friendly ? RWRGBALONG(0, 0, 127, 255) : RWRGBALONG(127, 0, 0, 255);
        case BLIP_COLOUR_DESTINATION:
            return RWRGBALONG(200, 200,   0, 255);
            
        default:
            CRGBA a((int)clr);
            return RWRGBALONG(a.r, a.g, a.b, 255);
    }
}

CRGBA rgbclr;
CRGBA& GetTraceTextColor(eBlipColour clr, bool friendly = false)
{
    switch(clr)
    {
        case BLIP_COLOUR_RED:
            return rgbclr = CRGBA(127,0,0,255);
        case BLIP_COLOUR_GREEN:
            return rgbclr = CRGBA(0,127,0,255);
        case BLIP_COLOUR_BLUE:
            return rgbclr = CRGBA(0,0,127,255);
        case BLIP_COLOUR_WHITE:
            return rgbclr = CRGBA(127,127,127,255);
        case BLIP_COLOUR_YELLOW:
            return rgbclr = CRGBA(200,200,0,255);
        case BLIP_COLOUR_PURPLE:
            return rgbclr = CRGBA(127,0,127,255);
        case BLIP_COLOUR_CYAN:
            return rgbclr = CRGBA(0,127,127,255);
        case BLIP_COLOUR_THREAT:
            return friendly ? rgbclr = CRGBA(0,0,127,255) : rgbclr = CRGBA(127,0,0,255);
        case BLIP_COLOUR_DESTINATION:
            return rgbclr = CRGBA(200,200,0,255);
            
        default:
            rgbclr = CRGBA((int)clr);
            rgbclr.a = 255;
            return rgbclr;
    }
}

void SetDistanceTextValues()
{
    CVector2D posn;
    TransformRadarPointToScreenSpace(posn, CVector2D(-1.0f, -1.0f));
    radarRect.left = posn.x + 2.0f;
    radarRect.bottom = posn.y - 2.0f;
    TransformRadarPointToScreenSpace(posn, CVector2D(1.0f, 1.0f));
    radarRect.right = posn.x - 2.0f;
    radarRect.top = posn.y + 2.0f;
            
    switch(pCfgGPSDrawDistancePosition->GetInt())
    {
        default:
        case 0: // Under
            g_nTextAlignment = ALIGN_CENTER;
            TransformRadarPointToScreenSpace(gpsDistanceTextPos, g_vecUnderRadar);
            gpsDistanceTextPos += vecTextOffset;
            gpsDistanceTextPos.y += textOffset;
            break;

        case 1: // Above
            g_nTextAlignment = ALIGN_CENTER;
            TransformRadarPointToScreenSpace(gpsDistanceTextPos, g_vecAboveRadar);
            gpsDistanceTextPos += vecTextOffset;
            gpsDistanceTextPos.y -= textOffset;
            break;

        case 2: // Left
            g_nTextAlignment = ALIGN_RIGHT;
            TransformRadarPointToScreenSpace(gpsDistanceTextPos, g_vecLeftRadar);
            gpsDistanceTextPos += vecTextOffset;
            gpsDistanceTextPos.x -= textOffset;
            break;

        case 3: // Right
            g_nTextAlignment = ALIGN_LEFT;
            TransformRadarPointToScreenSpace(gpsDistanceTextPos, g_vecRightRadar);
            gpsDistanceTextPos += vecTextOffset;
            gpsDistanceTextPos.x += textOffset;
            break;
            
        case 4: // Custom
            gpsDistanceTextPos = vecTextOffset;
            break;
    }

    int newAlign = pCfgGPSTextAlignment->GetInt();
    if(newAlign >= 0 && newAlign < 3)
    {
        g_nTextAlignment = (eFontAlignment)newAlign;
    }
}

inline void PreSetup2DVertexNearClip(RwOpenGLVertex &vertex, float nearClip)
{
    vertex.pos.z = nearClip;
}

inline void PreSetup2DVertexRecipClip(RwOpenGLVertex &vertex, float recipClip)
{
    vertex.rhw = recipClip;
}

inline void Setup2DVertex(RwOpenGLVertex &vertex, float x, float y, RwUInt32 color)
{
    vertex.pos.x = x;
    vertex.pos.y = y;
    vertex.color = color;
}

inline bool IsBMXNaviAllowed(CPlayerPed* player)
{
    return bAllowBMX ||
           (!bAllowBMX && player->m_pVehicle->m_nVehicleSubType != VEHICLE_TYPE_BMX);
}

inline bool IsInSupportedVehicle(CPlayerPed* player)
{
    return (player && 
            player->m_pVehicle &&
            player->m_PedFlags.bInVehicle &&
            player->m_pVehicle->m_nVehicleSubType != VEHICLE_TYPE_PLANE &&
            player->m_pVehicle->m_nVehicleSubType != VEHICLE_TYPE_HELI &&
            IsBMXNaviAllowed(player));
}

inline bool LaneDirectionRespected()
{
    return bRespectLanesDirection;
}

inline bool IsBoatNaviAllowed()
{
    return bAllowBoat;
}

char text[24];
unsigned short* textGxt = new unsigned short[0xFF];
DECL_HOOK(void, PreRenderEnd)
{
    PreRenderEnd();

    if(gpsDistance > 0.0f && !IsGamePaused() && IsRadarVisible())
    {
        static bool bInit = false;
        if(!bInit)
        {
            bInit = true;
            SetDistanceTextValues();
        }

        if(pCfgGPSDrawDistance->GetBool())
        {
            if(gpsDistance == 100000.0f)
            {
                if(bDisableFarFromRoadText) return;
                sprintf(text, "Far from the road!");
            }
            else
            {
                if(!bImperialUnits)
                {
                    if (gpsDistance >= 1000.0f) sprintf(text, "%.2fkm", 0.001f * gpsDistance);
                    else sprintf(text, "%dm", (int)gpsDistance);
                }
                else
                {
                    if (gpsDistance > 1609.344f) sprintf(text, "%.2fmil", (float)(0.000621371192237334 * (double)gpsDistance));
                    else sprintf(text, "%dyrd", (int)(gpsDistance * 1.094f));
                }
            }
            AsciiToGxtChar(text, textGxt);

            static CRGBA drawingColor;
            drawingColor = (!TargetBlip.m_nHandleIndex && !g_SelectedPOIHandle && pRedMarkerBlip) ? GetTraceTextColor(pRedMarkerBlip->m_nColour, pRedMarkerBlip->m_bFriendly) : rgbaWhite;
            if(!IsGamePaused()) drawingColor.a = GetRadarVisibility();

            FontSetOrientation(g_nTextAlignment);
            FontSetColor(&drawingColor);
            FontSetBackground(false, false);
            FontSetWrapx(500.0f);
            FontSetScale(textScale);
            FontSetStyle(FONT_SUBTITLES);
            FontSetProportional(true);
            FontSetDropShadowPosition(1);
            FontPrintString(gpsDistanceTextPos.x, gpsDistanceTextPos.y, textGxt);
            RenderFontBuffer();
        }
    }
    gpsDistance = 0;
}

DECL_HOOKv(InitRenderWare)
{
    InitRenderWare();
    InitializeConfigValues();
}

short nodesCount = 0;
float trashVar;
void DoPathDraw(CVector to, RwUInt32 color, bool isTargetBlip = false, float* dist = NULL, bool isPOITarget = false)
{
    CPlayerPed* player = FindPlayerPed(-1);
    if(!IsInSupportedVehicle(player)) return;
    
    bool isGamePaused = IsGamePaused(), bScissors = (!isGamePaused || !gMobileMenu->m_bDrawMenuMap);
    
    CVector& playerPos = player->GetPosition();
    DoPathSearch(ThePaths, LaneDirectionRespected() && player->m_pVehicle->m_nVehicleSubType != VEHICLE_TYPE_BOAT, playerPos, 
                 CNodeAddress(), to, resultNodes, &nodesCount, maxLoadedPathNodes, dist ? dist : &trashVar, 1000000.0f, NULL, 1000000.0f, false,
                 CNodeAddress(), false, player->m_pVehicle->m_nVehicleSubType == VEHICLE_TYPE_BOAT && IsBoatNaviAllowed());

    if(nodesCount > 0)
    {
        if(dist)
        {
            CPathNode* node = &ThePaths->pNodes[resultNodes[0].m_nAreaId][resultNodes[0].m_nNodeId];
            *dist += (node->GetPosition() - playerPos).Magnitude();
        }

        if(isTargetBlip && bScissors &&
           gpsDistance < pCfgClosestMaxGPSDistance->GetFloat())
        {
            // Stop navigation without deleting the selected POI icon.
            if(isPOITarget)
            {
                g_SelectedPOIHandle = 0;
            }
            else
            {
                gMobileMenu->m_TargetBlipHandle.m_nHandleIndex = 0;
                TargetBlip.m_nHandleIndex = 0;
            }
            return;
        }

        CPathNode* node;
        CVector2D nodePos;
        if (isGamePaused)
        {
            for (int i = 0; i < nodesCount; ++i)
            {
                node = &ThePaths->pNodes[resultNodes[i].m_nAreaId][resultNodes[i].m_nNodeId];
                nodePos = node->GetPosition2D();
                TransformRealWorldPointToRadarSpace(nodePos, nodePos);
                LimitRadarPoint(nodePos);
                TransformRadarPointToScreenSpace(nodePoints[i], nodePos);
                nodePoints[i] *= flMenuMapScaling;
            }
        }
        else
        {
            for (int i = 0; i < nodesCount; ++i)
            {
                node = &ThePaths->pNodes[resultNodes[i].m_nAreaId][resultNodes[i].m_nNodeId];
                nodePos = node->GetPosition2D();
                TransformRealWorldPointToRadarSpace(nodePos, nodePos);
                TransformRadarPointToScreenSpace(nodePoints[i], nodePos);
            }
        }

        if(IsRadarVisible() || isGamePaused)
        {
            if(*NearScreenZ != NearScreenZ_Cache)
            {
                NearScreenZ_Cache = *NearScreenZ;
                float nearScreen = NearScreenZ_Cache + 0.0001f;
                for(int i = 0; i < MAX_NODE_POINTS * 2; ++i)
                {
                    PreSetup2DVertexNearClip(lineVerts[i], nearScreen);
                }
            }
            if(*RecipNearClip != RecipNearClip_Cache)
            {
                RecipNearClip_Cache = *RecipNearClip;
                float recipClip = RecipNearClip_Cache;
                for(int i = 0; i < MAX_NODE_POINTS * 2; ++i)
                {
                    PreSetup2DVertexRecipClip(lineVerts[i], recipClip);
                }
            }

            if (bScissors) SetScissorRect(radarRect); // Scissors
            RwRenderStateSet(rwRENDERSTATETEXTURERASTER, NULL);

            // Build one continuous GPS strip. Shared vertices at every path node
            // remove the gaps and sharp disconnected joins between old segment quads.
            const int pointCount = nodesCount;
            float mapScale = 1.0f;
            if(isGamePaused)
            {
                float mp = gMobileMenu->m_fMapZoom - 140.0f;
                mp = clampint(140.0f, 960.0f, mp) / 960.0f + 0.4f;
                mapScale = mp;
            }

            const float halfWidth = lineWidth * mapScale;
            for(int i = 0; i < pointCount; ++i)
            {
                CVector2D previousNormal(0.0f, 1.0f);
                CVector2D nextNormal(0.0f, 1.0f);

                if(i > 0)
                {
                    CVector2D direction = CVector2D::Diff(nodePoints[i], nodePoints[i - 1]);
                    float length = sqrtf(direction.x * direction.x + direction.y * direction.y);
                    if(length > 0.0001f)
                        previousNormal = CVector2D(-direction.y / length, direction.x / length);
                }

                if(i + 1 < pointCount)
                {
                    CVector2D direction = CVector2D::Diff(nodePoints[i + 1], nodePoints[i]);
                    float length = sqrtf(direction.x * direction.x + direction.y * direction.y);
                    if(length > 0.0001f)
                        nextNormal = CVector2D(-direction.y / length, direction.x / length);
                }
                else
                {
                    nextNormal = previousNormal;
                }

                CVector2D miter;
                if(i == 0)
                {
                    miter = nextNormal;
                }
                else if(i == pointCount - 1)
                {
                    miter = previousNormal;
                }
                else
                {
                    miter = CVector2D(previousNormal.x + nextNormal.x,
                                       previousNormal.y + nextNormal.y);
                    float miterLength = sqrtf(miter.x * miter.x + miter.y * miter.y);
                    if(miterLength > 0.0001f)
                    {
                        miter.x /= miterLength;
                        miter.y /= miterLength;
                    }
                    else
                    {
                        miter = nextNormal;
                    }
                }

                float denominator = miter.x * nextNormal.x + miter.y * nextNormal.y;
                if(denominator < 0.35f) denominator = 0.35f;

                float miterWidth = halfWidth / denominator;
                const float maxMiterWidth = halfWidth * 2.5f;
                if(miterWidth > maxMiterWidth) miterWidth = maxMiterWidth;

                const float offsetX = miter.x * miterWidth;
                const float offsetY = miter.y * miterWidth;
                const int vertex = i * 2;

                Setup2DVertex(lineVerts[vertex],
                              nodePoints[i].x - offsetX,
                              nodePoints[i].y - offsetY, color);
                Setup2DVertex(lineVerts[vertex + 1],
                              nodePoints[i].x + offsetX,
                              nodePoints[i].y + offsetY, color);
            }

            RwIm2DRenderPrimitive(rwPRIMTYPETRISTRIP, lineVerts, pointCount * 2);
            if (bScissors) SetScissorRect(emptyRect); // Scissors
        }
    }

}

// Match a tap to a real POI trace using the same projection used to draw
// the full-screen map route.
static bool FindMapPOIAt(CVector2D touch, unsigned int& outHandle)
{
    if(!RsGlobal || !pRadarTrace || !TransformRealWorldPointToRadarSpace ||
       !TransformRadarPointToScreenSpace || !LimitRadarPoint ||
       RsGlobal->maximumHeight <= 0)
        return false;

    const float mapScale = flMenuMapScaling > 0.0f ?
                           flMenuMapScaling :
                           ((float)RsGlobal->maximumHeight / 448.0f);
    const float hitRadius = 18.0f * mapScale;
    const float hitRadiusSq = hitRadius * hitRadius;
    float bestDistanceSq = hitRadiusSq;
    int bestIndex = -1;

    for(int i = 0; i < 250; ++i)
    {
        tRadarTrace& trace = pRadarTrace[i];
        if(trace.m_nBlipDisplayFlag <= 0 ||
           trace.m_nBlipSprite == RADAR_SPRITE_NONE ||
           trace.m_nBlipSprite == RADAR_SPRITE_AMMUGUN)
            continue;

        CVector2D mapPos(trace.m_vecWorldPosition.x, trace.m_vecWorldPosition.y);
        TransformRealWorldPointToRadarSpace(mapPos, mapPos);
        LimitRadarPoint(mapPos);
        TransformRadarPointToScreenSpace(mapPos, mapPos);
        mapPos *= mapScale;

        const float dx = touch.x - mapPos.x;
        const float dy = touch.y - mapPos.y;
        const float distanceSq = dx * dx + dy * dy;
        if(distanceSq < bestDistanceSq)
        {
            bestDistanceSq = distanceSq;
            bestIndex = i;
        }
    }

    if(bestIndex < 0)
        return false;

    const tRadarTrace& selected = pRadarTrace[bestIndex];
    outHandle = (static_cast<unsigned int>(selected.m_nCounter) << 16) |
                static_cast<unsigned int>(bestIndex);
    return outHandle != 0;
}

DECL_HOOKv(MobileMenuUpdate, MobileMenu* self)
{
    MobileMenuUpdate(self);

    if(!self || !RsGlobal || RsGlobal->maximumHeight <= 0 || !IsGamePaused())
    {
        for(int i = 0; i < 4; ++i)
            g_MapTouchTracking[i] = false;
        return;
    }

    // MobileMenu offsets are confirmed for SA Android 2.00 ARM32 / 2.10 ARM64.
    const uintptr_t menuBase = reinterpret_cast<uintptr_t>(self);
    const bool mapOpen = *reinterpret_cast<const bool*>(menuBase + BYBIT(0x6D, 0x8D));
    if(!mapOpen)
    {
        for(int i = 0; i < 4; ++i)
            g_MapTouchTracking[i] = false;
        return;
    }

    CVector2D* pointerPositions =
        reinterpret_cast<CVector2D*>(menuBase + BYBIT(0x70, 0x90));
    const int* pointerStates =
        reinterpret_cast<const int*>(menuBase + BYBIT(0x90, 0xB0));

    const float mapScale = flMenuMapScaling > 0.0f ?
                           flMenuMapScaling :
                           ((float)RsGlobal->maximumHeight / 448.0f);
    const float tapSlop = 9.0f * mapScale;
    const float tapSlopSq = tapSlop * tapSlop;

    for(int pointer = 0; pointer < 4; ++pointer)
    {
        const int state = pointerStates[pointer];

        // Pressed=2, Down=3, Up=1, Released=0.
        // Wait for release and reject drags so map panning is not mistaken for a tap.
        if(state == 2)
        {
            g_MapTouchStart[pointer] = pointerPositions[pointer];
            g_MapTouchTracking[pointer] = true;
            continue;
        }
        if(state == 3)
        {
            if(!g_MapTouchTracking[pointer])
            {
                g_MapTouchStart[pointer] = pointerPositions[pointer];
                g_MapTouchTracking[pointer] = true;
            }
            continue;
        }
        if(state == 1 && g_MapTouchTracking[pointer])
        {
            const float dx = pointerPositions[pointer].x - g_MapTouchStart[pointer].x;
            const float dy = pointerPositions[pointer].y - g_MapTouchStart[pointer].y;
            const bool isTap = (dx * dx + dy * dy) <= tapSlopSq;
            g_MapTouchTracking[pointer] = false;

            if(!isTap)
                continue;

            unsigned int poiHandle = 0;
            if(!FindMapPOIAt(pointerPositions[pointer], poiHandle))
            {
                g_SelectedPOIHandle = 0;
                break;
            }

            g_SelectedPOIHandle = poiHandle;

            // Clear only a newly-created coordinate waypoint; preserve the POI trace.
            const unsigned int oldHandle =
                static_cast<unsigned int>(self->m_TargetBlipHandle.m_nHandleIndex);
            const unsigned int oldIndex = oldHandle & 0xFFFF;
            const unsigned int poiIndex = poiHandle & 0xFFFF;
            if(oldHandle != 0 && oldIndex < 250 && oldIndex != poiIndex)
            {
                tRadarTrace& oldTrace = pRadarTrace[oldIndex];
                if(oldTrace.m_nBlipSprite == RADAR_SPRITE_NONE &&
                   oldTrace.m_nColour == BLIP_COLOUR_DESTINATION)
                {
                    if(ClearRadarBlip) ClearRadarBlip(oldHandle);
                }
            }

            self->m_TargetBlipHandle.m_nHandleIndex = 0;
            TargetBlip.m_nHandleIndex = 0;
            gpsDistance = 0.0f;
            break;
        }
        else if(state <= 0)
        {
            g_MapTouchTracking[pointer] = false;
        }
    }
}

DECL_HOOKv(PostRadarDraw, bool b)
{
    PostRadarDraw(b);

    if(g_SelectedPOIHandle)
    {
        const unsigned int pendingHandle =
            static_cast<unsigned int>(gMobileMenu->m_TargetBlipHandle.m_nHandleIndex);
        const unsigned int pendingIndex = pendingHandle & 0xFFFF;
        const unsigned int poiIndex = g_SelectedPOIHandle & 0xFFFF;

        if(pendingHandle != 0)
        {
            if(pendingIndex < 250 && pendingIndex != poiIndex)
            {
                tRadarTrace& pendingTrace = pRadarTrace[pendingIndex];
                if(pendingTrace.m_nBlipSprite == RADAR_SPRITE_NONE &&
                   pendingTrace.m_nColour == BLIP_COLOUR_DESTINATION)
                    if(ClearRadarBlip) ClearRadarBlip(pendingHandle);
            }
            gMobileMenu->m_TargetBlipHandle.m_nHandleIndex = 0;
        }

        if(poiIndex < 250)
        {
            tRadarTrace& selectedTrace = pRadarTrace[poiIndex];
            const unsigned short expectedCounter =
                static_cast<unsigned short>((g_SelectedPOIHandle >> 16) & 0xFFFF);
            const bool validSelectedPOI =
                selectedTrace.m_nCounter == expectedCounter &&
                selectedTrace.m_nBlipDisplayFlag > 0 &&
                selectedTrace.m_nBlipSprite != RADAR_SPRITE_NONE &&
                selectedTrace.m_nBlipSprite != RADAR_SPRITE_AMMUGUN;

            if(validSelectedPOI)
            {
                CVector& bpos = selectedTrace.m_vecWorldPosition;
                if(bpos.z == 0)
                {
                    RequestCollision(&bpos, -1);
                    LoadAllRequestedModels(false);
                    bpos.z = FindGroundZForCoord(bpos.x, bpos.y) + 5.0f;
                }
                DoPathDraw(bpos, gpsLineColor, true, &gpsDistance, true);
            }
            else
            {
                g_SelectedPOIHandle = 0;
                TargetBlip.m_nHandleIndex = 0;
            }
        }
        else
        {
            g_SelectedPOIHandle = 0;
            TargetBlip.m_nHandleIndex = 0;
        }
    }
    else if(gMobileMenu->m_TargetBlipHandle.m_nHandleIndex)
    {
        bool isGamePaused = IsGamePaused();
        if(TargetBlip.m_nHandleIndex != gMobileMenu->m_TargetBlipHandle.m_nHandleIndex)
        {
            TargetBlip = gMobileMenu->m_TargetBlipHandle;
        }

        // Use the game's selected blip handle directly. The generation counter
        // prevents a recycled radar slot from silently becoming a different target.
        const unsigned int selectedHandle =
            static_cast<unsigned int>(gMobileMenu->m_TargetBlipHandle.m_nHandleIndex);
        const unsigned int selectedBlipId = gMobileMenu->m_TargetBlipHandle.m_nId;
        if(selectedBlipId < 250)
        {
            tRadarTrace& selectedTrace = pRadarTrace[selectedBlipId];
            const unsigned short expectedCounter =
                static_cast<unsigned short>((selectedHandle >> 16) & 0xFFFF);
            const bool validSelectedBlip =
                selectedHandle != 0 &&
                selectedTrace.m_nCounter == expectedCounter &&
                selectedTrace.m_nBlipDisplayFlag > 0;

            if(validSelectedBlip)
            {
                CVector& bpos = selectedTrace.m_vecWorldPosition;
                if(bpos.z == 0)
                {
                    RequestCollision(&bpos, -1);
                    LoadAllRequestedModels(false);
                    bpos.z = FindGroundZForCoord(bpos.x, bpos.y) + 5.0f;
                }
                DoPathDraw(bpos, gpsLineColor, true, &gpsDistance);
            }
            else
            {
                gMobileMenu->m_TargetBlipHandle.m_nHandleIndex = 0;
                TargetBlip.m_nHandleIndex = 0;
            }
        }
        else
        {
            gMobileMenu->m_TargetBlipHandle.m_nHandleIndex = 0;
            TargetBlip.m_nHandleIndex = 0;
        }
    }
    else
    {
        TargetBlip.m_nHandleIndex = 0;
    }
        
    pRedMarkerBlip = NULL;
    if(bAllowMission && IsOnAMission())
    {
        CPlayerPed* player = FindPlayerPed(-1);
        unsigned char count = 0, maxi = 0;
        float distances[250], maxdist;
        tRadarTrace* traces[250];
            
        for(unsigned char i = 0; i < 250; ++i)
        {
            tRadarTrace& trace = pRadarTrace[i];
            if(trace.m_nBlipSprite == RADAR_SPRITE_NONE &&
               trace.m_nBlipDisplayFlag > 1)
            {
                if(trace.m_nColour == BLIP_COLOUR_DESTINATION)
                {
                    pRedMarkerBlip = &trace;
                    break;
                }
                traces[count] = &trace;
                distances[count] = DistanceBetweenPoints(player->GetPosition(), trace.m_vecWorldPosition);
                ++count;
            }
        }
            
        if(count > 0)
        {
            maxdist = distances[0];
            for(unsigned char i = 1; i < count; ++i)
            {
                if(distances[i] > maxdist)
                {
                    maxi = i;
                    maxdist = distances[i];
                }
            }
            pRedMarkerBlip = traces[maxi];
        }
                
        if(pRedMarkerBlip)
        {
            CEntity *handle;
            switch(pRedMarkerBlip->m_nBlipType)
            {
                case BLIP_CAR:
                    if((handle = GetPoolVeh(pRedMarkerBlip->m_nEntityHandle)) != NULL)
                        DoPathDraw(handle->GetPosition(), GetTraceColor(pRedMarkerBlip->m_nColour, pRedMarkerBlip->m_bFriendly), false, (!TargetBlip.m_nHandleIndex && !g_SelectedPOIHandle) ? &gpsDistance : NULL);
                    break;
                        
                case BLIP_CHAR:
                    if((handle = GetPoolPed(pRedMarkerBlip->m_nEntityHandle)) != NULL)
                        DoPathDraw(handle->GetPosition(), GetTraceColor(pRedMarkerBlip->m_nColour, pRedMarkerBlip->m_bFriendly), false, !TargetBlip.m_nHandleIndex ? &gpsDistance : NULL);
                    break;
                        
                case BLIP_OBJECT:
                    if((handle = GetPoolObj(pRedMarkerBlip->m_nEntityHandle)) != NULL)
                        DoPathDraw(handle->GetPosition(), GetTraceColor(pRedMarkerBlip->m_nColour, pRedMarkerBlip->m_bFriendly), false, !TargetBlip.m_nHandleIndex ? &gpsDistance : NULL);
                    break;
                    
                case BLIP_PICKUP:
                {
                    CPickup* p = &aPickUps[pRedMarkerBlip->m_ScriptHandle.m_nId];
                    DoPathDraw(UncompressLargeVector(p->m_vecPos), GetTraceColor(pRedMarkerBlip->m_nColour, pRedMarkerBlip->m_bFriendly), false, !TargetBlip.m_nHandleIndex ? &gpsDistance : NULL);
                    break;
                }
                        
                case BLIP_COORD:
                case BLIP_CONTACT_POINT:
                    DoPathDraw(pRedMarkerBlip->m_vecWorldPosition, GetTraceColor(pRedMarkerBlip->m_nColour, pRedMarkerBlip->m_bFriendly), false, !TargetBlip.m_nHandleIndex ? &gpsDistance : NULL);
                    break;
                    
                default:
                    break;
            }
        }
    }
}

DECL_HOOKv(LoadSceneForPathNodes, CPathFind* self, CVector center)
{
    memset(ToBeStreamed, 0, 64);
    CPlayerPed* player = FindPlayerPed(-1);

    if(player)
    {
        MarkRegionsForCoors(self, center, 4300.0f);
        MarkRegionsForCoors(self, player->GetPosition(), 4300.0f);
    }
    else
    {
        MarkRegionsForCoors(self, center, 4300.0f);
    }
    for(int i = 0; i < 64; ++i)
    {
        if(ToBeStreamed[i] != 0) RequestModel(25511 + i, STREAMING_NONE);
    }
}

static CVector mapcorner1 = { -3000.0f, -3000.0f, 20.0f };
static CVector mapcorner2 = { -3000.0f,  3000.0f, 20.0f };
static CVector mapcorner3 = {  3000.0f, -3000.0f, 20.0f };
static CVector mapcorner4 = {  3000.0f,  3000.0f, 20.0f };
DECL_HOOKv(UpdateStreaming, CPathFind *self, bool forceLoad)
{
    if(!forceLoad && !*ExtraPathsNeeded && (*m_snTimeInMilliseconds ^ *m_snPreviousTimeInMilliseconds) < 512) return;
    memset(ToBeStreamed, 0, 64);

    MarkRegionsForCoors(self, mapcorner1, 4300.0f);
    MarkRegionsForCoors(self, mapcorner2, 4300.0f);
    MarkRegionsForCoors(self, mapcorner3, 4300.0f);
    MarkRegionsForCoors(self, mapcorner4, 4300.0f);

    CPlayerPed* player = FindPlayerPed(-1);
    if(player) MarkRegionsForCoors(self, player->GetPosition(), 4300.0f);
    if(*ExtraPathsNeeded)
    {
        MarkRegionsForCoors(self, *ExtraPathPos, 4300.0f);
        *ExtraPathsNeeded = false;
    }
    for(int i = 0; i < 64; ++i)
    {
        if(ToBeStreamed[i] != 0)
        {
            if(self->pNodes[i] == NULL) RequestModel(25511 + i, STREAMING_KEEP_IN_MEMORY);
        }
        else if(self->pNodes[i] != NULL) RemoveModel(25511 + i);
    }
}

#ifdef AML64
uintptr_t DoPathFind_BackTo;
__attribute__((optnone)) __attribute__((naked)) void DoPathFind_Inject(void)
{
    asm("MOV W2, WZR\nMOV W9, WZR\nEOR W12, W8, #1");
    asm volatile("MOV X8, %0" :: "r"(&aNodesToBeCleared_NEW[0]));
    asm volatile("STR W1, [X8]");
    asm volatile("MOV X16, %0\n" :: "r"(DoPathFind_BackTo));
    asm("BR X16");
}
#endif

ON_MOD_LOAD()
{
    logger->SetTag("GPS AML");
    pGTASA = aml->GetLib("libGTASA.so");
    hGTASA = aml->GetLibHandle("libGTASA.so");

    pCfgClosestMaxGPSDistance = cfg->Bind("ClosestMaxGPSDistance", 40.0f);
    pCfgClosestMaxGPSDistance->Clamp(0.0f, 200.0f);

    pCfgGPSMaxPathNodesLoaded = cfg->Bind("GPSMaxPathNodesLoaded", 50000);
    pCfgGPSMaxPathNodesLoaded->Clamp(5000, MAX_NODE_POINTS);
    maxLoadedPathNodes = pCfgGPSMaxPathNodesLoaded->GetInt();
    delete pCfgGPSMaxPathNodesLoaded;
    
    pCfgGPSLineColorRGB = cfg->Bind("GPSLineColorRGB", STRINGIFY(GPS_LINE_R)" " STRINGIFY(GPS_LINE_G)" " STRINGIFY(GPS_LINE_B)" " STRINGIFY(GPS_LINE_A));
    lineWidth = cfg->GetFloat("GPSLineWidth", 4.0f);
    pCfgGPSDrawDistance = cfg->Bind("GPSDrawDistance", true);
    pCfgGPSDrawDistancePosition = cfg->Bind("GPSDrawDistancePos", 0); // 0 under, 1 above, 2 left, 3 right, 4 custom
    pCfgGPSDrawDistanceTextScale = cfg->Bind("GPSDrawDistanceTextScale", 1.0f);
    pCfgGPSDrawDistanceTextOffset = cfg->Bind("GPSDrawDistanceTextOffset", "0.0 0.0");
    pCfgGPSTextAlignment = cfg->Bind("GPSTextAlignment", "-1");
    bAllowBMX = cfg->GetBool("AllowBMX", false);
    bAllowBoat = cfg->GetBool("AllowBoatNavi", true);
    bAllowMission = cfg->GetBool("MissionRoutes", true);
    bImperialUnits = cfg->GetBool("UseImperialUnits", false); // People need this. https://github.com/juicermv/GTA-GPS-Redux/issues/13
    bRespectLanesDirection = cfg->GetBool("RespectLanesDirection", false);
    bDisableFarFromRoadText = cfg->GetBool("DisableFarFromRoadText", false);
    
    int r, g, b, a, sscanfed = sscanf(pCfgGPSLineColorRGB->GetString(), "%d %d %d %d", &r, &g, &b, &a);
    if(sscanfed == 4 && IsRGBValue(r) && IsRGBValue(g) && IsRGBValue(b) && IsRGBValue(a))
    {
        gpsLineColor = RWRGBALONG(r, g, b, a);
    }
    else if(sscanfed == 3 && IsRGBValue(r) && IsRGBValue(g) && IsRGBValue(b))
    {
        gpsLineColor = RWRGBALONG(r, g, b, 255);
    }
    else
    {
        pCfgGPSLineColorRGB->SetString(STRINGIFY(GPS_LINE_R)" " STRINGIFY(GPS_LINE_G)" " STRINGIFY(GPS_LINE_B)" " STRINGIFY(GPS_LINE_A));
        cfg->Save();
    }
    delete pCfgGPSLineColorRGB;
    
    cfg->Bind("Author", "", "About")->SetString("[-=KILL MAN=-]"); cfg->ClearLast();
    cfg->Bind("IdeasFrom", "", "About")->SetString("DK22Pac, JuniorDjjr, juicermv"); cfg->ClearLast();
    cfg->Bind("Discord", "", "About")->SetString("https://discord.gg/2MY7W39kBg"); cfg->ClearLast();
    cfg->Bind("GitHub", "", "About")->SetString("https://github.com/AndroidModLoader/GTASA_GPS"); cfg->ClearLast();
    cfg->Save();

    // Init

    for(int i = 0; i < maxLoadedPathNodes; ++i) *(uint32_t*)(&aNodesToBeCleared_NEW[i]) = 0xFFFFFFFF;

    // Hooks

    HOOKPLT(PreRenderEnd,                       pGTASA + BYBIT(0x6737EC, 0x845EC8));
    HOOKPLT(InitRenderWare,                     pGTASA + BYBIT(0x66F2D0, 0x8432F0));
    HOOK(PostRadarDraw,                         aml->GetSym(hGTASA, "_ZN6CRadar20DrawRadarGangOverlayEb"));
    HOOK(MobileMenuUpdate,                       aml->GetSym(hGTASA, "_ZN10MobileMenu6UpdateEv"));
    HOOKBLX(LoadSceneForPathNodes,              pGTASA + BYBIT(0x2D4AFE + 0x1, 0x3970DC));
    HOOK(UpdateStreaming,                       aml->GetSym(hGTASA, "_ZN9CPathFind15UpdateStreamingEb"));

    // Vars

    SET_TO(ThePaths,                            aml->GetSym(hGTASA, "ThePaths"));
    SET_TO(gMobileMenu,                         aml->GetSym(hGTASA, "gMobileMenu"));
    SET_TO(RsGlobal,                            aml->GetSym(hGTASA, "RsGlobal"));
    SET_TO(NearScreenZ,                         aml->GetSym(hGTASA, "_ZN9CSprite2d11NearScreenZE"));
    SET_TO(RecipNearClip,                       aml->GetSym(hGTASA, "_ZN9CSprite2d13RecipNearClipE"));
    SET_TO(pRadarTrace,                         aml->GetSym(hGTASA, "_ZN6CRadar13ms_RadarTraceE"));
    SET_TO(m_UserPause,                         aml->GetSym(hGTASA, "_ZN6CTimer11m_UserPauseE"));
    SET_TO(m_CodePause,                         aml->GetSym(hGTASA, "_ZN6CTimer11m_CodePauseE"));

    SET_TO(FindPlayerPed,                       aml->GetSym(hGTASA, "_Z13FindPlayerPedi"));
    SET_TO(FindPlayerCoors,                     aml->GetSym(hGTASA, "_Z15FindPlayerCoorsi"));
    SET_TO(FindGroundZForCoord,                 aml->GetSym(hGTASA, "_ZN6CWorld19FindGroundZForCoordEff"));
    SET_TO(DoPathSearch,                        aml->GetSym(hGTASA, "_ZN9CPathFind12DoPathSearchEh7CVector12CNodeAddressS0_PS1_PsiPffS2_fbS1_bb"));
    SET_TO(TransformRadarPointToRealWorldSpace, aml->GetSym(hGTASA, "_ZN6CRadar35TransformRadarPointToRealWorldSpaceER9CVector2DRKS0_"));
    SET_TO(TransformRealWorldPointToRadarSpace, aml->GetSym(hGTASA, "_ZN6CRadar35TransformRealWorldPointToRadarSpaceER9CVector2DRKS0_"));
    SET_TO(TransformRadarPointToScreenSpace,    aml->GetSym(hGTASA, "_ZN6CRadar32TransformRadarPointToScreenSpaceER9CVector2DRKS0_"));
    SET_TO(LimitRadarPoint,                     aml->GetSym(hGTASA, "_ZN6CRadar15LimitRadarPointER9CVector2D"));
    SET_TO(RwRenderStateSet,                    aml->GetSym(hGTASA, "_Z16RwRenderStateSet13RwRenderStatePv"));
    SET_TO(RwIm2DRenderPrimitive,               aml->GetSym(hGTASA, "_Z28RwIm2DRenderPrimitive_BUGFIX15RwPrimitiveTypeP14RwOpenGLVertexi"));
    SET_TO(SetScissorRect,                      aml->GetSym(hGTASA, "_ZN7CWidget10SetScissorER5CRect"));
    SET_TO(ClearRadarBlip,                      aml->GetSym(hGTASA, "_ZN6CRadar9ClearBlipEi"));
    SET_TO(FontSetOrientation,                  aml->GetSym(hGTASA, "_ZN5CFont14SetOrientationEh"));
    SET_TO(FontSetColor,                        aml->GetSym(hGTASA, "_ZN5CFont8SetColorE5CRGBA"));
    SET_TO(FontSetBackground,                   aml->GetSym(hGTASA, "_ZN5CFont13SetBackgroundEhh"));
    SET_TO(FontSetWrapx,                        aml->GetSym(hGTASA, "_ZN5CFont8SetWrapxEf"));
    SET_TO(FontSetStyle,                        aml->GetSym(hGTASA, "_ZN5CFont12SetFontStyleEh"));
    SET_TO(FontSetScale,                        aml->GetSym(hGTASA, "_ZN5CFont8SetScaleEf"));
    SET_TO(FontSetEdge,                         aml->GetSym(hGTASA, "_ZN5CFont7SetEdgeEa"));
    SET_TO(FontSetProportional,                 aml->GetSym(hGTASA, "_ZN5CFont15SetProportionalEh"));
    SET_TO(FontSetDropShadowPosition,           aml->GetSym(hGTASA, "_ZN5CFont21SetDropShadowPositionEa"));
    SET_TO(FontSetDropColor,                    aml->GetSym(hGTASA, "_ZN5CFont12SetDropColorE5CRGBA"));
    SET_TO(FontPrintString,                     aml->GetSym(hGTASA, "_ZN5CFont11PrintStringEffPt"));
    SET_TO(AsciiToGxtChar,                      aml->GetSym(hGTASA, "_Z14AsciiToGxtCharPKcPt"));
    SET_TO(RenderFontBuffer,                    aml->GetSym(hGTASA, "_ZN5CFont16RenderFontBufferEv"));
    SET_TO(IsOnAMission,                        aml->GetSym(hGTASA, "_ZN11CTheScripts18IsPlayerOnAMissionEv"));
    SET_TO(GetPoolPed,                          aml->GetSym(hGTASA, "_ZN6CPools6GetPedEi"));
    SET_TO(GetPoolVeh,                          aml->GetSym(hGTASA, "_ZN6CPools10GetVehicleEi"));
    SET_TO(GetPoolObj,                          aml->GetSym(hGTASA, "_ZN6CPools9GetObjectEi"));
    SET_TO(RequestModel,                        aml->GetSym(hGTASA, "_ZN10CStreaming12RequestModelEii"));
    SET_TO(RemoveModel,                         aml->GetSym(hGTASA, "_ZN10CStreaming11RemoveModelEi"));
    SET_TO(LoadAllRequestedModels,              aml->GetSym(hGTASA, "_ZN10CStreaming22LoadAllRequestedModelsEb"));
    SET_TO(MarkRegionsForCoors,                 aml->GetSym(hGTASA, "_ZN9CPathFind19MarkRegionsForCoorsE7CVectorf"));
    SET_TO(RequestCollision,                    aml->GetSym(hGTASA, "_ZN9CColStore16RequestCollisionERK7CVectori"));

    SET_TO(aWidgets,                            *(void**)(pGTASA + BYBIT(0x67947C, 0x850910)));
    SET_TO(aPickUps,                            *(void**)(pGTASA + BYBIT(0x678BF8, 0x84F818)));
    SET_TO(ExtraPathsNeeded,                    pGTASA + BYBIT(0x7AEE04, 0x9905C8));
    SET_TO(ExtraPathPos,                        pGTASA + BYBIT(0x7AEDF8, 0x9905BC));
    SET_TO(ToBeStreamed,                        aml->GetSym(hGTASA, "ToBeStreamed"));
    SET_TO(m_snTimeInMilliseconds,              aml->GetSym(hGTASA, "_ZN6CTimer22m_snTimeInMillisecondsE"));
    SET_TO(m_snPreviousTimeInMilliseconds,      aml->GetSym(hGTASA, "_ZN6CTimer30m_snPreviousTimeInMillisecondsE"));

    // Patches

    aml->Write32(pGTASA + BYBIT(0x315B06, 0x3DBE58), BYBIT(MOVWBits::Create(maxLoadedPathNodes-1, 2), MOVBits::Create(maxLoadedPathNodes-1, 18, false))); // 4999 -> maxLoadedPathNodes-1
    aml->Write32(pGTASA + BYBIT(0x315BC4, 0x3DBE48), BYBIT(MOVWBits::Create(maxLoadedPathNodes-50, 2), MOVBits::Create(maxLoadedPathNodes-50, 14, false))); // 4950 -> maxLoadedPathNodes-50

  #ifdef AML32
    aml->WriteAddr(pGTASA + 0x315D30, (uintptr_t)aNodesToBeCleared_NEW - 0x31598A - pGTASA);
    aml->WriteAddr(pGTASA + 0x315D34, (uintptr_t)aNodesToBeCleared_NEW - 0x315BE2 - pGTASA);
    aml->WriteAddr(pGTASA + 0x315D38, (uintptr_t)aNodesToBeCleared_NEW - 0x315D08 - pGTASA);
    aml->WriteAddr(pGTASA + 0x315D3C, (uintptr_t)aNodesToBeCleared_NEW - 0x315B20 - pGTASA);
  #else // AML64
    aml->WriteAddr(pGTASA + 0x9904B0, (uintptr_t)&aNodesToBeCleared_NEW[0]); // using original aNodesToBeCleared as a mapping
    aml->Redirect(pGTASA + 0x3DBE30, (uintptr_t)DoPathFind_Inject); DoPathFind_BackTo = pGTASA + 0x3DBE40;
    aml->Write32(pGTASA + 0x3DBE40, 0xB0002DA1); aml->Write32(pGTASA + 0x3DBE60, 0xF9425821);
    aml->Write32(pGTASA + 0x3DC0B0, 0x90002DA9); aml->Write32(pGTASA + 0x3DC0B8, 0xF9425929);
    aml->Write32(pGTASA + 0x3DC238, 0x90002DA9); aml->Write32(pGTASA + 0x3DC240, 0xF9425929);
  #endif
}
// Temporary CI validation marker for Better GPS v1.5.3.
