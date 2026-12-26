/*
**	Command & Conquer Generals Zero Hour(tm)
**	Copyright 2025 Electronic Arts Inc.
**
**	This program is free software: you can redistribute it and/or modify
**	it under the terms of the GNU General Public License as published by
**	the Free Software Foundation, either version 3 of the License, or
**	(at your option) any later version.
**
**	This program is distributed in the hope that it will be useful,
**	but WITHOUT ANY WARRANTY; without even the implied warranty of
**	MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
**	GNU General Public License for more details.
**
**	You should have received a copy of the GNU General Public License
**	along with this program.  If not, see <http://www.gnu.org/licenses/>.
*/

////////////////////////////////////////////////////////////////////////////////
//																																						//
//  (c) 2001-2003 Electronic Arts Inc.																				//
//																																						//
////////////////////////////////////////////////////////////////////////////////

// TerrainTex.h
// Class to generate texture for terrain.
// Author: John Ahlquist, April 2001

#pragma once

//#define DO_8STAGE_TERRAIN_PASS		//optimized terrain rendering for Nvidia based cards

#include "WW3D2/texture.h"
#include "WWMath/matrix3d.h"
#include "Common/AsciiString.h"

class WorldHeightMap;
#define TILE_OFFSET 8

/// Direct3D 12 mode replacement for D3DXFilterTexture(tex, nullptr, 0, D3DX_FILTER_BOX): box filters mip levels 1..n from level 0 on the CPU.
void TerrainTex_Build_DX12_Mips(TextureClass *tex);

/** ***********************************************************************
**                             TerrainTextureClass
***************************************************************************/
class TerrainTextureClass : public TextureClass
{
	W3DMPO_CODE(TerrainTextureClass)
protected:
	virtual void Apply(unsigned int stage) override;

public:
		/// Create texture for a height map. With twiceSize both sides are doubled: the texture coordinates are fractions
		/// of the texture, so everything else goes on with the ordinary size.
		TerrainTextureClass(int height, Bool twiceSize);

		/// Create texture for a height map.
		TerrainTextureClass(int height, int width);

		// just use default destructor. ~TerrainTextureClass();
public:
	int update(WorldHeightMap *htMap); ///< Sets the pixels, and returns the actual height of the texture.
	Bool updateFlat(WorldHeightMap *htMap, Int xCell, Int yCell, Int cellWidth, Int pixelsPerCell); ///< Sets the pixels.
	void setLOD(Int LOD);
protected:
	int updateTerrainTextureDX12(WorldHeightMap *htMap); ///< Direct3D 12 mode body of update().
	int updateTerrainTextureHD(WorldHeightMap *htMap, SurfaceClass *surface, Int height); ///< update() in twice the resolution.
	Bool updateFlatTerrainTextureDX12(WorldHeightMap *htMap, Int xCell, Int yCell, Int cellWidth, Int pixelsPerCell); ///< Direct3D 12 mode body of updateFlat().
};


class AlphaTerrainTextureClass : public TextureClass
{
	W3DMPO_CODE(AlphaTerrainTextureClass)
protected:
		virtual void Apply(unsigned int stage) override;
public:
		// Create texture for a height map.
		AlphaTerrainTextureClass(TextureClass *pBaseTex );

		// just use default destructor. ~TerrainTextureClass();

};

/** ***********************************************************************
**                             AlphaEdgeTextureClass
***************************************************************************/
class AlphaEdgeTextureClass : public TextureClass
{
	W3DMPO_CODE(AlphaEdgeTextureClass)
protected:
	virtual void Apply(unsigned int stage) override;
	int update256(WorldHeightMap *htMap);///< Sets the pixels, and returns the actual height of the texture.

public:
		/// Create texture for a height map.
		AlphaEdgeTextureClass(int height, MipCountType mipLevelCount = MIP_LEVELS_3 );

		// just use default destructor. ~TerrainTextureClass();
public:
	int update(WorldHeightMap *htMap); ///< Sets the pixels, and returns the actual height of the texture.
protected:
	int updateAlphaEdgeTextureDX12(WorldHeightMap *htMap); ///< Direct3D 12 mode body of update().
};

class LightMapTerrainTextureClass : public TextureClass
{
	W3DMPO_CODE(LightMapTerrainTextureClass)
protected:
		virtual void Apply(unsigned int stage) override;

public:
		// Create texture from a height map.
		LightMapTerrainTextureClass( AsciiString name, MipCountType mipLevelCount = MIP_LEVELS_ALL );

		// just use default destructor.
};

class ScorchTextureClass : public TextureClass
{
	W3DMPO_CODE(ScorchTextureClass)
protected:
		virtual void Apply(unsigned int stage) override;

public:
		// Create texture.
		ScorchTextureClass( MipCountType mipLevelCount = MIP_LEVELS_3 );

		// just use default destructor. ~ScorchTextureClass();
};

class CloudMapTerrainTextureClass : public TextureClass
{
	W3DMPO_CODE(CloudMapTerrainTextureClass)
protected:
		virtual void Apply(unsigned int stage) override;

protected:
		float m_xSlidePerSecond ;	 ///< How far the clouds move per second.
		float m_ySlidePerSecond ;	 ///< How far the clouds move per second.
		int	  m_curTick;
		float m_xOffset;
		float m_yOffset;


public:
		// Create texture from a height map.
		CloudMapTerrainTextureClass( MipCountType mipLevelCount = MIP_LEVELS_ALL );

		// just use default destructor. ~TerrainTextureClass();

		void restore();
};
