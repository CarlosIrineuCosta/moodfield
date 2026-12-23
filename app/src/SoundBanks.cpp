#include "SoundBanks.h"

#include "Sounds.h"

using namespace juce;

/** The makers use many names for the same type. Returns an empty string for presets that make no sound alone. */
static String bankFor (const String& folder)
{
    struct Names { const char* bank; const char* folders; };
    static constexpr std::array table {
        Names { "Atmospheres", "Ambiance|Ambiances|Ambience|Atmospheres|Soundscapes|Textures|Drones" },
        Names { "Bells", "Bells|Mallets" },
        Names { "Basses", "Bass|Basses" },
        Names { "Voices", "Vox|Voices|Vocals" },
        Names { "Keys and organs", "Keys|Organs" },
        Names { "Guitars and plucks", "Guitars|Plucks" },
        Names { "Brass and winds", "Brass|Winds|Woodwinds" },
        Names { "Synths", "Synths|Polysynths|Modelled" },
        Names { "Sequences and rhythms", "Sequences|Arps|Rhythms" },
        Names { "Drums and percussion", "Drums|Percussion" },
        Names { "", "Templates|Tutorials|Vocoder|Audio In" },
    };
    for (const auto& entry : table)
        if (StringArray::fromTokens (entry.folders, "|", {}).contains (folder, true))
            return entry.bank;
    return folder;
}

void SoundBanks::read (const File& surgeData)
{
    data = surgeData;
    banks.clear();
    if (! data.isDirectory())
        return;

    Bank first { "First choice", {} };
    for (const auto& sound : sounds)
        if (data.getChildFile (sound.file).existsAsFile())
            first.items.push_back ({ sound.name, String (sound.file).fromFirstOccurrenceOf ("/", false, false).upToFirstOccurrenceOf ("/", false, false),
                                     sound.name, sound.gainDb, sound.file });

    std::map<String, std::vector<Item>> found;
    const auto add = [&] (const File& category, const String& maker)
    {
        if (const auto bank = bankFor (category.getFileName()); bank.isNotEmpty())
            for (const auto& file : category.findChildFiles (File::findFiles, true, "*.fxp"))
            {
                const auto path = file.getRelativePathFrom (data).replaceCharacter ('\\', '/');
                found[bank].push_back ({ file.getFileNameWithoutExtension(), maker, path, {}, path });
            }
    };
    for (const auto& category : data.getChildFile ("patches_factory").findChildFiles (File::findDirectories, false))
        add (category, "Surge XT");
    for (const auto& maker : data.getChildFile ("patches_3rdparty").findChildFiles (File::findDirectories, false))
        for (const auto& category : maker.findChildFiles (File::findDirectories, false))
            add (category, maker.getFileName());

    banks.push_back (std::move (first));
    const auto take = [&] (const String& name)
    {
        auto items = std::move (found[name]);
        found.erase (name);
        if (items.empty())
            return;
        std::sort (items.begin(), items.end(), [] (const Item& a, const Item& b)
        {
            const auto order = a.name.compareNatural (b.name);
            return order != 0 ? order < 0 : a.id < b.id;
        });
        banks.push_back ({ name, std::move (items) });
    };
    for (const auto* name : { "Pads", "Atmospheres", "Bells", "Keys and organs", "Strings", "Voices", "Guitars and plucks", "Basses" })
        take (name); // The most useful banks for slow music come first.
    while (! found.empty())
        take (String (found.begin()->first));
}

const SoundBanks::Item* SoundBanks::find (const String& id) const
{
    for (const auto& bank : banks)
        for (const auto& item : bank.items)
            if (item.id == id)
                return &item;
    return nullptr;
}

var SoundBanks::describe() const
{
    Array<var> list;
    for (const auto& bank : banks)
    {
        Array<var> items;
        for (const auto& item : bank.items)
        {
            auto* entry = new DynamicObject();
            entry->setProperty ("id", item.id);
            entry->setProperty ("name", item.name);
            entry->setProperty ("maker", item.maker);
            items.add (var (entry));
        }
        auto* entry = new DynamicObject();
        entry->setProperty ("name", bank.name);
        entry->setProperty ("sounds", items);
        list.add (var (entry));
    }
    return list;
}
