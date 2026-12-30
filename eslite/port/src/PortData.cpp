// ES-lite port: the data diet (Stage 1b). See PortData.h.
#include "PortData.h"

#include "Files.h"
#include "GameData.h"
#include "image/ImageBuffer.h"
#include "image/Mask.h"
#include "image/MaskManager.h"
#include "image/Sprite.h"
#include "image/SpriteSet.h"
#include "System.h"

#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <map>
#include <sstream>
#include <unordered_set>
#include <vector>

using namespace std;

namespace PortData {
	bool diet = true;
	bool check = false;
	LoadContext context;
	filesystem::path spriteTable = "/work/eslite/assets/sprites.tsv";
	filesystem::path maskFile;
	unsigned long missionReads = 0;
	unsigned long long missionReadBytes = 0;

	namespace {
		vector<filesystem::path> files;

		uint16_t FileIndex(const filesystem::path &path)
		{
			for(size_t i = 0; i < files.size(); ++i)
				if(files[i] == path)
					return static_cast<uint16_t>(i);
			files.push_back(path);
			return static_cast<uint16_t>(files.size() - 1);
		}

		// A root line starts with something other than whitespace or a comment.
		bool IsRootLine(const string &text, size_t lineStart)
		{
			if(lineStart >= text.size())
				return false;
			char c = text[lineStart];
			return c != ' ' && c != '\t' && c != '\r' && c != '\n' && c != '#';
		}

		// The first token of a line (quotes removed), and its second for "on X" / "to X".
		string Key(const string &line, size_t start)
		{
			auto token = [&line](size_t &i) {
				while(i < line.size() && (line[i] == ' ' || line[i] == '\t'))
					++i;
				string out;
				if(i < line.size() && (line[i] == '"' || line[i] == '`'))
				{
					char quote = line[i++];
					while(i < line.size() && line[i] != quote)
						out += line[i++];
					++i;
				}
				else
					while(i < line.size() && line[i] != ' ' && line[i] != '\t' && line[i] != '\r')
						out += line[i++];
				return out;
			};
			size_t i = start;
			string first = token(i);
			if(first == "on" || first == "to")
				return first + " " + token(i);
			return first;
		}
	}



	ChunkReader::ChunkReader(const filesystem::path &path)
		: text(Files::Read(path))
	{
		source.file = FileIndex(path);
	}



	bool ChunkReader::Next(string &chunk)
	{
		slimMission = false;
		if(pos >= text.size())
			return false;
		size_t start = pos;
		if(!diet)
			pos = text.size();
		else
		{
			// Skip to the next line that starts a root node.
			size_t end = text.find('\n', pos);
			while(end != string::npos && !IsRootLine(text, end + 1))
				end = text.find('\n', end + 1);
			pos = (end == string::npos ? text.size() : end + 1);
		}
		source.offset = static_cast<uint32_t>(start);
		source.length = static_cast<uint32_t>(pos - start);
		chunk.assign(text, start, pos - start);
		if(diet && Key(chunk, 0) == "mission")
		{
			if(check)
				fullText = chunk;
			chunk = SlimMission(chunk);
			slimMission = true;
		}
		if(pos >= text.size())
			string().swap(text);
		return true;
	}



	// Mission::CanOffer reads the location, source, "to offer", "to fail", repeat and
	// the offer, accept, decline and defer actions; of those, MissionAction::CanBeDone
	// reads only payments, outfits, ships, requirements, system and planet filters and
	// "can trigger after failure". An action with none of these is left out.
	string SlimMission(const string &text)
	{
		static const unordered_set<string> dropTop = {
			"npc", "timer", "substitutions", "description", "blocked", "waypoint", "stopover",
			"destination", "to accept", "to complete"};
		static const unordered_set<string> keepActions = {"on offer", "on accept", "on decline", "on defer"};
		static const unordered_set<string> keepInAction = {
			"payment", "outfit", "give", "take", "require", "system", "planet", "can trigger after failure"};

		struct Line { size_t start, end, width; };
		vector<Line> lines;
		for(size_t i = 0; i < text.size(); )
		{
			size_t end = text.find('\n', i);
			end = (end == string::npos ? text.size() : end + 1);
			size_t w = i;
			while(w < end && (text[w] == ' ' || text[w] == '\t'))
				++w;
			// Keep only lines with content; comments are not needed.
			if(w < end && text[w] != '\n' && text[w] != '\r' && text[w] != '#')
				lines.push_back({i, end, w - i});
			i = end;
		}

		string out;
		out.reserve(text.size() / 4);
		size_t dropDeeperThan = SIZE_MAX;
		size_t childWidth = SIZE_MAX;
		size_t actionWidth = SIZE_MAX;
		size_t actionChildWidth = SIZE_MAX;
		// An action's own line, written only once one of its children is kept.
		const Line *actionLine = nullptr;
		for(size_t n = 0; n < lines.size(); ++n)
		{
			const Line &line = lines[n];
			if(n == 0)
			{
				out.append(text, line.start, line.end - line.start);
				continue;
			}
			if(line.width > dropDeeperThan)
				continue;
			dropDeeperThan = SIZE_MAX;
			if(childWidth == SIZE_MAX)
				childWidth = line.width;
			if(line.width <= actionWidth)
			{
				actionWidth = actionChildWidth = SIZE_MAX;
				actionLine = nullptr;
			}

			string key = Key(text, line.start + line.width);
			if(line.width == childWidth)
			{
				if(dropTop.contains(key) || (key.starts_with("on ") && !keepActions.contains(key)))
				{
					dropDeeperThan = line.width;
					continue;
				}
				if(keepActions.contains(key))
				{
					actionWidth = line.width;
					actionLine = &line;
					continue;
				}
			}
			else if(actionWidth != SIZE_MAX && line.width > actionWidth)
			{
				if(actionChildWidth == SIZE_MAX)
					actionChildWidth = line.width;
				if(line.width == actionChildWidth)
				{
					if(!keepInAction.contains(key))
					{
						dropDeeperThan = line.width;
						continue;
					}
					if(actionLine)
					{
						out.append(text, actionLine->start, actionLine->end - actionLine->start);
						actionLine = nullptr;
					}
				}
			}
			out.append(text, line.start, line.end - line.start);
		}
		return out;
	}



	namespace {
		// name TAB frames, then per frame: number of outlines, and per outline: number of points and their coordinates.
		// Only the first frame, or all frames of the moving sprites in use.
		map<string, vector<Mask>> ReadMasks(bool first)
		{
			map<string, vector<Mask>> all;
			if(maskFile.empty())
				return all;
			ifstream in(maskFile);
			if(!in)
			{
				fprintf(stderr, "ERROR no outlines in %s\n", maskFile.string().c_str());
				exit(1);
			}
			for(string line; getline(in, line); )
			{
				size_t tab = line.find('\t');
				if(line.empty() || line[0] == '#' || tab == string::npos)
					continue;
				const char *p = line.c_str() + tab;
				char *next;
				auto number = [&]() { double v = strtod(p, &next); p = next; return v; };
				const string name = line.substr(0, tab);
				const size_t frames = static_cast<size_t>(number());
				if(!frames || (!first && (frames < 2 || !SpriteSet::Modify(name)->portUsed)))
					continue;
				vector<Mask> &masks = all[name];
				masks.resize(first ? 1 : frames);
				for(Mask &mask : masks)
				{
					vector<vector<Point>> lines(static_cast<size_t>(number()));
					for(auto &outline : lines)
					{
						outline.resize(static_cast<size_t>(number()));
						for(Point &point : outline)
						{
							double x = number();
							point = Point(x, number());
						}
					}
					mask.PortSet(std::move(lines));
				}
			}
			return all;
		}
	}



	void WriteMasks(const filesystem::path &path)
	{
		FILE *out = fopen(path.string().c_str(), "w");
		if(!out)
			return;
		fprintf(out, "# name\tframes, per frame outlines, per outline points x y (traced by Endless Sky v0.11.4 from its images)\n");
		SpriteSet::PortForEach([out](const Sprite &sprite) {
			if(!(sprite.Name().starts_with("ship/") || sprite.Name().starts_with("asteroid/")) || sprite.Frames() < 1)
				return;
			const vector<Mask> &masks = GameData::GetMaskManager().GetMasks(&sprite, Point(1., 1.));
			fprintf(out, "%s\t%zu", sprite.Name().c_str(), masks.size());
			for(const Mask &mask : masks)
			{
				fprintf(out, " %zu", mask.Outlines().size());
				for(const auto &outline : mask.Outlines())
				{
					fprintf(out, " %zu", outline.size());
					for(const Point &p : outline)
						fprintf(out, " %.9g %.9g", static_cast<double>(p.X()), static_cast<double>(p.Y()));
				}
			}
			fputc('\n', out);
		});
		fclose(out);
	}



	bool LoadSprites()
	{
		map<string, vector<Mask>> traced = ReadMasks(true);
		ifstream in(spriteTable);
		if(!in)
			return false;
		for(string line; getline(in, line); )
		{
			if(line.empty() || line[0] == '#')
				continue;
			size_t tab = line.find('\t');
			istringstream fields(line.substr(tab + 1));
			float width = 0.f, height = 0.f;
			int frames = 0, swizzleFrames = 0, loaded = 0;
			double area = 0.;
			fields >> width >> height >> frames >> swizzleFrames >> loaded >> area;
			string name = line.substr(0, tab);
			Sprite *sprite = SpriteSet::Modify(name);
			sprite->PortSet(width, height, frames, swizzleFrames, loaded, area);
			// Ships and asteroids get collision masks, as ImageSet makes them when it loads
			// the images (here from the sprite's size: see Mask::Create).
			if((name.starts_with("ship/") || name.starts_with("asteroid/")) && frames > 0)
			{
				// One outline does for all frames (Body::GetMask), until LoadMasks brings the others.
				vector<Mask> masks(1);
				auto it = traced.find(name);
				if(it != traced.end())
					masks = std::move(it->second);
				else
				{
					ImageBuffer buffer(1);
					buffer.Allocate(static_cast<int>(width), static_cast<int>(height));
					masks[0].Create(buffer, 0, name);
				}
				GameData::GetMaskManager().SetMasks(sprite, std::move(masks));
			}
		}
		return true;
	}



	void LoadMasks()
	{
		// The rocks of a system are asked for by name only when somebody comes there.
		for(const auto &it : GameData::Systems())
			for(const System::Asteroid &a : it.second.Asteroids())
				if(!a.Type())
					SpriteSet::Get("asteroid/" + a.Name() + "/spin");
		size_t sprites = 0, outlines = 0;
		for(auto &[name, masks] : ReadMasks(false))
		{
			const Sprite *sprite = SpriteSet::Get(name);
			if(masks.size() != static_cast<size_t>(sprite->Frames()))
			{
				fprintf(stderr, "ERROR %s has %d frames, but %zu outlines\n", name.c_str(), sprite->Frames(), masks.size());
				exit(1);
			}
			++sprites;
			outlines += masks.size();
			GameData::GetMaskManager().SetMasks(sprite, std::move(masks));
		}
		printf("MASKS %zu moving sprites in use, %zu outlines\n", sprites, outlines);
	}



	void WriteSprites(const filesystem::path &path)
	{
		FILE *out = fopen(path.string().c_str(), "w");
		if(!out)
			return;
		fprintf(out, "# name\twidth height frames swizzle-mask-frames loaded area (Endless Sky v0.11.4)\n");
		SpriteSet::PortForEach([out](const Sprite &sprite) {
			fprintf(out, "%s\t%.9g %.9g %d %d %d %.17g\n", sprite.Name().c_str(), sprite.Width(), sprite.Height(),
				sprite.Frames(), sprite.SwizzleMaskFrames(), sprite.IsLoaded() ? 1 : 0, sprite.Area());
		});
		fclose(out);
	}



	string Read(const SourceRef &ref)
	{
		ifstream in(files.at(ref.file), ios::in | ios::binary);
		in.seekg(ref.offset);
		string out(ref.length, '\0');
		in.read(out.data(), ref.length);
		out.resize(static_cast<size_t>(in.gcount()));
		++missionReads;
		missionReadBytes += out.size();
		return out;
	}
}
