/* ImageBuffer.cpp (ES-lite port)
Endless Sky's ImageBuffer without PNG/JPEG/AVIF decoders. Image sizes come from
the manifest made by tools/image_manifest.py (read from the file headers of
v0.11.4); no pixel memory is allocated, so sprites get their real dimensions
and frame counts but no texture. Images that have a raw pixel file
(tools/png_to_raw.py) are loaded for real: the fonts, whose glyph advances are
measured from the pixels. Based on source/image/ImageBuffer.cpp of Endless Sky
v0.11.4 (GPL-3.0-or-later); this file is under the same licence.
*/

#include "image/ImageBuffer.h"

#include "Files.h"
#include "image/ImageFileData.h"
#include "Logger.h"
#include "PortConfig.h"

#include <cstdio>
#include <fstream>
#include <malloc.h>
#include <set>
#include <string>
#include <unordered_map>
#include <utility>

using namespace std;

namespace {
	const set<string> PNG_EXTENSIONS{".png"};
	const set<string> JPG_EXTENSIONS{".jpg", ".jpeg", ".jpe"};
	const set<string> AVIF_EXTENSIONS{".avif", ".avifs"};
	const set<string> IMAGE_EXTENSIONS = []()
	{
		set<string> extensions(PNG_EXTENSIONS);
		extensions.insert(JPG_EXTENSIONS.begin(), JPG_EXTENSIONS.end());
		extensions.insert(AVIF_EXTENSIONS.begin(), AVIF_EXTENSIONS.end());
		return extensions;
	}();
	const set<string> IMAGE_SEQUENCE_EXTENSIONS = AVIF_EXTENSIONS;

	const unordered_map<string, pair<int, int>> &Manifest()
	{
		static const unordered_map<string, pair<int, int>> manifest = []()
		{
			size_t before = mallinfo().uordblks;
			unordered_map<string, pair<int, int>> result;
			ifstream in(PortConfig::imageManifest, ios::in | ios::binary);
			if(!in)
				Logger::Log("Unable to read the image manifest " + PortConfig::imageManifest.string(),
					Logger::Level::ERROR);
			string line;
			while(getline(in, line))
			{
				if(line.empty() || line[0] == '#')
					continue;
				size_t tab1 = line.find('\t');
				size_t tab2 = line.find('\t', tab1 + 1);
				if(tab1 == string::npos || tab2 == string::npos)
					continue;
				result.emplace(line.substr(0, tab1),
					make_pair(stoi(line.substr(tab1 + 1, tab2 - tab1 - 1)), stoi(line.substr(tab2 + 1))));
			}
			PortConfig::manifestHeapBytes = mallinfo().uordblks - before;
			return result;
		}();
		return manifest;
	}

	void Premultiply(ImageBuffer &buffer, int frame, BlendingMode blend)
	{
		for(int y = 0; y < buffer.Height(); ++y)
		{
			uint32_t *it = buffer.Begin(y, frame);
			for(uint32_t *end = it + buffer.Width(); it != end; ++it)
			{
				uint64_t value = *it;
				uint64_t alpha = (value & 0xFF000000) >> 24;
				uint64_t red = (((value & 0xFF0000) * alpha) / 255) & 0xFF0000;
				uint64_t green = (((value & 0xFF00) * alpha) / 255) & 0xFF00;
				uint64_t blue = (((value & 0xFF) * alpha) / 255) & 0xFF;
				value = red | green | blue;
				if(blend == BlendingMode::HALF_ADDITIVE)
					alpha >>= 2;
				if(blend != BlendingMode::ADDITIVE)
					value |= (alpha << 24);
				*it = static_cast<uint32_t>(value);
			}
		}
	}
}



const set<string> &ImageBuffer::ImageExtensions()
{
	return IMAGE_EXTENSIONS;
}



const set<string> &ImageBuffer::ImageSequenceExtensions()
{
	return IMAGE_SEQUENCE_EXTENSIONS;
}



ImageBuffer::ImageBuffer(int frames)
	: width(0), height(0), frames(frames), pixels(nullptr)
{
}



ImageBuffer::~ImageBuffer()
{
	Clear();
}



void ImageBuffer::Clear(int frames)
{
	delete [] pixels;
	pixels = nullptr;
	this->frames = frames;
}



// Records the size. Memory is only allocated by Read() for images with raw pixels.
void ImageBuffer::Allocate(int width, int height)
{
	if(pixels || !width || !height || !frames)
		return;
	this->width = width;
	this->height = height;
}



int ImageBuffer::Width() const
{
	return width;
}



int ImageBuffer::Height() const
{
	return height;
}



int ImageBuffer::Frames() const
{
	return frames;
}



// Without pixels, assume that half of the bounding box is opaque.
double ImageBuffer::CalculateArea() const
{
	if(!pixels)
		return .5 * width * height;
	double area = 0.;
	for(int i = 0; i < frames; ++i)
		for(int y = 0; y < height; ++y)
		{
			const uint32_t *it = Begin(y, i);
			for(const uint32_t *end = it + width; it != end; ++it)
				if(*it & 0xFF000000)
					++area;
		}
	return area / frames;
}



const uint32_t *ImageBuffer::Pixels() const
{
	return pixels;
}



uint32_t *ImageBuffer::Pixels()
{
	return pixels;
}



const uint32_t *ImageBuffer::Begin(int y, int frame) const
{
	return pixels ? pixels + width * (y + height * frame) : nullptr;
}



uint32_t *ImageBuffer::Begin(int y, int frame)
{
	return pixels ? pixels + width * (y + height * frame) : nullptr;
}



bool ImageBuffer::ShrinkToHalfSize()
{
	if(width < 2 || height < 2)
		return false;
	if(!pixels)
	{
		width /= 2;
		height /= 2;
		return true;
	}
	ImageBuffer result(frames);
	result.width = width / 2;
	result.height = height / 2;
	result.pixels = new uint32_t[result.width * result.height * frames];
	unsigned char *begin = reinterpret_cast<unsigned char *>(pixels);
	unsigned char *out = reinterpret_cast<unsigned char *>(result.pixels);
	for(int y = 0; y < result.height * frames; ++y)
	{
		unsigned char *aIt = begin + (4 * width) * (2 * y);
		unsigned char *aEnd = aIt + 4 * 2 * result.width;
		unsigned char *bIt = begin + (4 * width) * (2 * y + 1);
		for( ; aIt != aEnd; aIt += 4, bIt += 4)
			for(int channel = 0; channel < 4; ++channel, ++aIt, ++bIt, ++out)
				*out = (static_cast<unsigned>(aIt[0]) + static_cast<unsigned>(bIt[0])
					+ static_cast<unsigned>(aIt[4]) + static_cast<unsigned>(bIt[4]) + 2) / 4;
	}
	swap(width, result.width);
	swap(height, result.height);
	swap(pixels, result.pixels);
	return true;
}



int ImageBuffer::Read(const ImageFileData &data, int frame, bool onlyDimensions)
{
	if(!IMAGE_EXTENSIONS.contains(data.extension))
		return 0;

	string rel = data.path.lexically_normal().lexically_relative(Files::Resources()).generic_string();

	// Real pixels, if a raw file was made for this image.
	if(!onlyDimensions && !PortConfig::rawImageRoot.empty())
	{
		ifstream raw(PortConfig::rawImageRoot / (rel + ".raw"), ios::in | ios::binary);
		uint32_t size[2] = {0, 0};
		if(raw && raw.read(reinterpret_cast<char *>(size), sizeof(size)) && size[0] && size[1])
		{
			if(!pixels)
			{
				width = size[0];
				height = size[1];
				pixels = new uint32_t[static_cast<size_t>(width) * height * frames];
			}
			if(static_cast<int>(size[0]) != width || static_cast<int>(size[1]) != height)
				return 0;
			raw.read(reinterpret_cast<char *>(Begin(0, frame)), static_cast<streamsize>(4) * width * height);
			if(data.blendingMode != BlendingMode::PREMULTIPLIED_ALPHA)
				Premultiply(*this, frame, data.blendingMode);
			return 1;
		}
	}

	const auto &manifest = Manifest();
	auto it = manifest.find(rel);
	if(it == manifest.end())
		return 0;
	if(!width)
		Allocate(it->second.first, it->second.second);
	else if(width != it->second.first || height != it->second.second)
		return 0;
	return 1;
}
