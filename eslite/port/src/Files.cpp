/* Files.cpp (ES-lite port)
Endless Sky's Files class on a virtual file index instead of the OS file system.
The index (one relative path per line, made by tools/make_index.sh from the
v0.11.4 tree) lists every file of the game, including images and sounds that
are not on disk: their names are what the loaders need. Reads of real files
go through std::fstream; writes (preferences, saves, logs) are kept in memory.
Based on source/Files.cpp of Endless Sky v0.11.4 (GPL-3.0-or-later); this file
is under the same licence.
*/

#include "Files.h"
#include "PortPack.h"

#include "Logger.h"

#include <algorithm>
#include <cstdio>
#include <fstream>
#include <iostream>
#include <map>
#include <set>
#include <sstream>
#include <stdexcept>

using namespace std;

namespace {
	filesystem::path resources;
	filesystem::path config;

	filesystem::path dataPath;
	filesystem::path imagePath;
	filesystem::path soundPath;
	filesystem::path savePath;
	filesystem::path pilotPath;
	filesystem::path userPluginPath;
	filesystem::path globalPluginPath;
	filesystem::path testPath;

	// Every file under the resource root, as relative generic paths.
	set<string> resourceFiles;
	set<string> resourceDirs;
	// Files written under the config root during this run.
	map<string, string> configFiles;
	unsigned changes = 0;
	set<string> configDirs;

	enum class Root { NONE, RESOURCES, CONFIG };

	Root Relative(const filesystem::path &path, string &rel)
	{
		filesystem::path p = path.lexically_normal();
		if(Files::IsParent(resources, p))
		{
			rel = p.lexically_relative(resources).generic_string();
			if(rel == ".")
				rel.clear();
			return Root::RESOURCES;
		}
		if(Files::IsParent(config, p))
		{
			rel = p.lexically_relative(config).generic_string();
			if(rel == ".")
				rel.clear();
			return Root::CONFIG;
		}
		return Root::NONE;
	}

	void AddParents(set<string> &dirs, const string &rel)
	{
		for(size_t pos = rel.find('/'); pos != string::npos; pos = rel.find('/', pos + 1))
			dirs.insert(rel.substr(0, pos));
	}

	// All entries of a sorted set below the given directory.
	template<class Visit>
	void ForEachBelow(const set<string> &entries, const string &dir, Visit visit)
	{
		string prefix = dir.empty() ? string() : dir + '/';
		for(auto it = entries.lower_bound(prefix); it != entries.end() && it->starts_with(prefix); ++it)
			visit(it->substr(prefix.size()));
	}

	// Index entries left out with --exclude (a content subset, or no images).
	vector<string> excluded;

	bool IsExcluded(const string &rel)
	{
		for(const string &prefix : excluded)
			if(rel == prefix || (rel.starts_with(prefix) && rel[prefix.size()] == '/'))
				return true;
		return false;
	}

	void LoadIndex(const filesystem::path &indexPath)
	{
		ifstream in(indexPath, ios::in | ios::binary);
		if(!in)
			throw runtime_error("Unable to read the file index " + indexPath.string());
		string line;
		while(getline(in, line))
		{
			if(!line.empty() && line.back() == '\r')
				line.pop_back();
			if(line.empty() || line[0] == '#' || IsExcluded(line))
				continue;
			resourceFiles.insert(line);
			AddParents(resourceDirs, line);
		}
	}
}



void Files::Init(const char *const *argv)
{
	filesystem::path indexPath;
	for(const char *const *it = argv + 1; *it; ++it)
	{
		string arg = *it;
		if((arg == "-r" || arg == "--resources") && *(it + 1))
			resources = *++it;
		else if((arg == "-c" || arg == "--config") && *(it + 1))
			config = *++it;
		else if(arg == "--index" && *(it + 1))
			indexPath = *++it;
		else if(arg == "--exclude" && *(it + 1))
		{
			// Comma-separated list of paths relative to the resource root.
			string list = *++it;
			for(size_t start = 0; start <= list.size(); )
			{
				size_t end = list.find(',', start);
				if(end == string::npos)
					end = list.size();
				if(end > start)
					excluded.push_back(list.substr(start, end - start));
				start = end + 1;
			}
		}
	}
	if(resources.empty())
		resources = "/work/upstream/endless-sky";
	if(config.empty())
		config = "/eslite-config";
	if(indexPath.empty())
		indexPath = "/work/eslite/build/eslite-index.txt";
	resources = resources.lexically_normal();
	config = config.lexically_normal();
	LoadIndex(indexPath);

	dataPath = resources / "data";
	imagePath = resources / "images";
	soundPath = resources / "sounds";
	globalPluginPath = resources / "plugins";
	savePath = config / "saves";
	pilotPath = config / "pilots";
	userPluginPath = config / "plugins";
	testPath = resources / "tests";
	for(const char *dir : {"saves", "pilots", "plugins"})
		configDirs.insert(dir);

	if(!resourceFiles.contains("credits.txt") || !Exists(dataPath))
		throw runtime_error("Unable to find the resource directories!");
}



const filesystem::path &Files::Resources()
{
	return resources;
}



const filesystem::path &Files::Config()
{
	return config;
}



const filesystem::path &Files::Data()
{
	return dataPath;
}



const filesystem::path &Files::Images()
{
	return imagePath;
}



const filesystem::path &Files::Sounds()
{
	return soundPath;
}



const filesystem::path &Files::Saves()
{
	return savePath;
}



const filesystem::path &Files::Pilots()
{
	return pilotPath;
}



const filesystem::path &Files::UserPlugins()
{
	return userPluginPath;
}



const filesystem::path &Files::GlobalPlugins()
{
	return globalPluginPath;
}



const filesystem::path &Files::Tests()
{
	return testPath;
}



vector<filesystem::path> Files::List(const filesystem::path &directory)
{
	vector<filesystem::path> list;
	string rel;
	Root root = Relative(directory, rel);
	if(root == Root::RESOURCES)
		ForEachBelow(resourceFiles, rel, [&](const string &name)
		{
			if(name.find('/') == string::npos)
				list.emplace_back(directory / name);
		});
	else if(root == Root::CONFIG)
		for(const auto &it : configFiles)
		{
			filesystem::path p(it.first);
			if(p.parent_path().generic_string() == rel)
				list.emplace_back(config / p);
		}
	sort(list.begin(), list.end());
	return list;
}



vector<filesystem::path> Files::ListDirectories(const filesystem::path &directory)
{
	vector<filesystem::path> list;
	string rel;
	Root root = Relative(directory, rel);
	const set<string> *dirs = root == Root::RESOURCES ? &resourceDirs : root == Root::CONFIG ? &configDirs : nullptr;
	if(dirs)
		ForEachBelow(*dirs, rel, [&](const string &name)
		{
			if(name.find('/') == string::npos)
				list.emplace_back(directory / name);
		});
	sort(list.begin(), list.end());
	return list;
}



vector<filesystem::path> Files::RecursiveList(const filesystem::path &directory)
{
	vector<filesystem::path> list;
	string rel;
	if(Relative(directory, rel) == Root::RESOURCES)
		ForEachBelow(resourceFiles, rel, [&](const string &name)
		{
			list.emplace_back(directory / name);
		});
	sort(list.begin(), list.end());
	return list;
}



bool Files::Exists(const filesystem::path &filePath)
{
	string rel;
	Root root = Relative(filePath, rel);
	if(root == Root::RESOURCES)
		return rel.empty() || resourceFiles.contains(rel) || resourceDirs.contains(rel);
	if(root == Root::CONFIG)
		return rel.empty() || configFiles.contains(rel) || configDirs.contains(rel);
	return false;
}



filesystem::file_time_type Files::Timestamp(const filesystem::path &)
{
	return {};
}



bool Files::Copy(const filesystem::path &from, const filesystem::path &to)
{
	string relFrom, relTo;
	if(Relative(from, relFrom) != Root::CONFIG || Relative(to, relTo) != Root::CONFIG)
		return false;
	auto it = configFiles.find(relFrom);
	if(it == configFiles.end())
		return false;
	configFiles[relTo] = it->second;
	++changes;
	return true;
}



void Files::Move(const filesystem::path &from, const filesystem::path &to)
{
	if(Copy(from, to))
		Delete(from);
}



void Files::Delete(const filesystem::path &filePath)
{
	string rel;
	if(Relative(filePath, rel) == Root::CONFIG)
		changes += configFiles.erase(rel);
}



// Get the filename from a path.
string Files::Name(const filesystem::path &path)
{
	return path.filename().string();
}



std::string Files::NameNoExtension(const std::filesystem::path &path)
{
	string name = path.filename().string();
	return name.substr(0, name.length() - path.extension().string().length());
}



// Validate that a filename doesn't contain any illegal characters.
bool Files::IsValidCharacter(char32_t ch)
{
	static const string FORBIDDEN = "/\\?*:|\"<>";
	return FORBIDDEN.find(ch) == FORBIDDEN.npos;
}



bool Files::IsValid(const string &filename)
{
	return !filename.empty() && all_of(filename.begin(), filename.end(), IsValidCharacter);
}



size_t Files::MaxFilenameLength(const filesystem::path &)
{
	return 250;
}



bool Files::IsParent(const filesystem::path &parent, const filesystem::path &child)
{
	if(distance(child.begin(), child.end()) < distance(parent.begin(), parent.end()))
		return false;
	return equal(parent.begin(), parent.end(), child.begin());
}



shared_ptr<iostream> Files::Open(const filesystem::path &path, bool write)
{
	// Written data is discarded unless it goes through Files::Write.
	if(write)
		return shared_ptr<iostream>(new stringstream(ios::in | ios::out | ios::binary));

	string rel;
	Root root = Relative(path, rel);
	if(root == Root::CONFIG)
	{
		auto it = configFiles.find(rel);
		if(it == configFiles.end())
			return {};
		return shared_ptr<iostream>(new stringstream(PortPack::Unpack(it->second), ios::in | ios::binary));
	}
	if(root == Root::RESOURCES && !resourceFiles.contains(rel))
		return {};
	auto file = make_shared<fstream>(path, ios::in | ios::binary);
	if(!*file)
		return {};
	return file;
}



string Files::Read(const filesystem::path &path)
{
	string rel;
	if(Relative(path, rel) == Root::CONFIG)
	{
		auto it = configFiles.find(rel);
		return it == configFiles.end() ? string() : PortPack::Unpack(it->second);
	}
	return Read(Open(path));
}



string Files::Read(shared_ptr<iostream> file)
{
	if(!file)
		return "";
	return string{istreambuf_iterator<char>{*file}, {}};
}



void Files::Write(const filesystem::path &path, const string &data)
{
	PortWrite(path, data);
}



void Files::PortWrite(const filesystem::path &path, string_view data)
{
	string rel;
	if(Relative(path, rel) == Root::CONFIG)
	{
		string packed = data.size() < PortPack::SHORTEST ? string(data) : PortPack::Pack(data);
		auto it = configFiles.find(rel);
		if(it != configFiles.end() && it->second == packed)
			return;
		configFiles[rel] = std::move(packed);
		++changes;
		AddParents(configDirs, rel);
	}
}



void Files::Write(shared_ptr<iostream> file, const string &data)
{
	if(!file)
		return;
	*file << data;
	file->flush();
}



void Files::CreateFolder(const filesystem::path &path)
{
	string rel;
	if(Relative(path, rel) == Root::CONFIG && !rel.empty())
	{
		configDirs.insert(rel);
		AddParents(configDirs, rel);
	}
}



void Files::OpenUserPluginFolder()
{
}



void Files::OpenUserSavesFolder()
{
}



void Files::LogErrorToFile(const string &message)
{
	fputs(message.c_str(), stderr);
	fputc('\n', stderr);
}



// All written files, and some texts of the caller with names that begin with "/", as one block of bytes: "ESKEEP1\n", then for each
// its name, a tab, its length, a line end and its bytes; at the end a line with the checksum of everything before.
string Files::PortPack(const map<string, string> &more)
{
	// Exactly as much memory as needed: this block stays, and it must not leave holes behind.
	size_t size = 32;
	for(const map<string, string> *list : {&more, static_cast<const map<string, string> *>(&configFiles)})
		for(const auto &[name, data] : *list)
			size += name.size() + data.size() + 12;
	string out;
	out.reserve(size);
	out = "ESKEEP1\n";
	for(const map<string, string> *list : {&more, static_cast<const map<string, string> *>(&configFiles)})
		for(const auto &[name, data] : *list)
			out.append(name).append(1, '\t').append(to_string(data.size())).append(1, '\n').append(data);
	uint32_t h = 2166136261u;
	for(char c : out)
		h = (h ^ static_cast<uint8_t>(c)) * 16777619u;
	return out.append("\tend ").append(to_string(h)).append(1, '\n');
}



bool Files::PortUnpack(const string &block, map<string, string> &more)
{
	if(!block.starts_with("ESKEEP1\n"))
		return false;
	const size_t last = block.rfind("\tend ");
	uint32_t h = 2166136261u;
	for(size_t i = 0; i < last && i < block.size(); ++i)
		h = (h ^ static_cast<uint8_t>(block[i])) * 16777619u;
	if(last == string::npos || strtoul(block.c_str() + last + 5, nullptr, 10) != h)
		return false;
	for(size_t at = 8; at < last; )
	{
		const size_t tab = block.find('\t', at), end = block.find('\n', at);
		if(tab == string::npos || end == string::npos || tab > end)
			return false;
		const string name = block.substr(at, tab - at);
		const size_t length = strtoul(block.c_str() + tab + 1, nullptr, 10);
		if(end + 1 + length > last)
			return false;
		if(name.starts_with('/'))
			more[name] = block.substr(end + 1, length);
		else
		{
			configFiles[name] = block.substr(end + 1, length);
			AddParents(configDirs, name);
		}
		at = end + 1 + length;
	}
	++changes;
	return true;
}



unsigned Files::PortChanges()
{
	return changes;
}
