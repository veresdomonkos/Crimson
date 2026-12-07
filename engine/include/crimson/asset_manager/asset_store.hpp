#pragma once
#include <algorithm>
#include <filesystem>
#include <functional>
#include <optional>
#include <system_error>
#include <unordered_map>
#include <utility>
#include <vector>

#include "crimson/asset_manager/asset_importer.hpp"

namespace crimson
{
    class AssetLoader;

    // What can be done to a store without knowing its type, for what goes over every type of asset. A store keeps the
    // assets of one type that were loaded or asked about, and runs its importer on them for the loader.
    class AssetStoreBase
    {
    public:
        virtual ~AssetStoreBase() = default;

        [[nodiscard]] virtual AssetImporterBase& Importer() = 0;

        [[nodiscard]] virtual bool IsLoaded(AssetID id) const = 0;

        // Unloads it, and drops what it kept
        virtual void Forget(AssetID id, GpuResourceManager& gpu) = 0;
        virtual void UnloadAll(GpuResourceManager& gpu) = 0;

        // The assets that were tried and use this one
        [[nodiscard]] virtual std::vector<AssetID> UsersOf(AssetID used) const = 0;

        // The assets that were tried, and whose file or one it included changed since. A file that can't be looked at
        // counts as unchanged, as it may be in the middle of being saved.
        [[nodiscard]] virtual std::vector<AssetID> ChangedOnDisk() const = 0;

        // Loads it for the first time, if it wasn't tried yet. One that fails is logged, once.
        virtual void Load(AssetID id, AssetLoader& loader) = 0;

        // Makes it again from its file. One that fails keeps the version it had. On success the users are updated before
        // the old version is freed, as they may still be using it.
        virtual bool Reload(AssetID id, AssetLoader& loader, const std::function<void()>& updateUsers) = 0;

        // Updates a user of an asset that was loaded again or, if removed, is gone. Returns whether its handle changed.
        virtual bool UpdateUser(AssetID user, AssetID used, bool removed, AssetLoader& loader) = 0;

        // Lets one that failed be tried again, from its file
        virtual void Retry(AssetID id) = 0;
    };

    // The slots of one type, and the bookkeeping around them. How an asset is made from its source is for the store that
    // derives from it.
    template <typename T>
    class AssetStore : public AssetStoreBase
    {
    public:
        struct Slot
        {
            std::optional<LoadedAsset<T>> Loaded;
            bool Failed = false; // not tried again until something about it changes

            std::optional<AssetData<T>> Data; // what it is using, which edits may have made different from its file
            std::vector<std::pair<std::filesystem::path, std::filesystem::file_time_type>> Files; // its own file, then the ones it included, as of its last import
            std::vector<AssetID> Uses;

            [[nodiscard]] bool Tried() const { return Loaded || Failed; }
        };

        Slot& GetOrCreate(AssetID id) { return m_slots[id]; }

        [[nodiscard]] Slot* Find(AssetID id)
        {
            const auto it = m_slots.find(id);
            return it != m_slots.end() ? &it->second : nullptr;
        }

        [[nodiscard]] const Slot* Find(AssetID id) const
        {
            const auto it = m_slots.find(id);
            return it != m_slots.end() ? &it->second : nullptr;
        }

        [[nodiscard]] bool IsLoaded(AssetID id) const override
        {
            const Slot* slot = Find(id);
            return slot && slot->Loaded;
        }

        void Forget(AssetID id, GpuResourceManager& gpu) override
        {
            if (Slot* slot = Find(id))
            {
                Unload(*slot, gpu);
                m_slots.erase(id);
            }
        }

        void UnloadAll(GpuResourceManager& gpu) override
        {
            for (auto& [id, slot] : m_slots)
                Unload(slot, gpu);
        }

        [[nodiscard]] std::vector<AssetID> UsersOf(AssetID used) const override
        {
            std::vector<AssetID> users;

            for (const auto& [id, slot] : m_slots)
            {
                if (slot.Tried() && std::ranges::find(slot.Uses, used) != slot.Uses.end())
                    users.push_back(id);
            }

            return users;
        }

        [[nodiscard]] std::vector<AssetID> ChangedOnDisk() const override
        {
            std::vector<AssetID> changed;

            for (const auto& [id, slot] : m_slots)
            {
                if (!slot.Tried())
                    continue;

                const bool differs = std::ranges::any_of(slot.Files, [](const auto& file)
                {
                    std::error_code error;
                    const std::filesystem::file_time_type now = std::filesystem::last_write_time(file.first, error);
                    return !error && now != file.second;
                });

                if (differs)
                    changed.push_back(id);
            }

            return changed;
        }

        void Retry(AssetID id) override
        {
            Slot* slot = Find(id);
            if (!slot)
                return;

            slot->Failed = false;

            // Not in use, so nothing depends on what it kept, and the next load reads the file
            if (!slot->Loaded)
                slot->Data.reset();
        }

        // Iterates (AssetID, Slot) pairs. Nothing may be added or removed meanwhile.
        auto begin() { return m_slots.begin(); }
        auto end() { return m_slots.end(); }
    protected:
        // Frees what the importer made
        virtual void UnloadAsset(LoadedAsset<T>& asset, GpuResourceManager& gpu) = 0;

        void Unload(Slot& slot, GpuResourceManager& gpu)
        {
            if (slot.Loaded)
            {
                UnloadAsset(*slot.Loaded, gpu);
                slot.Loaded.reset();
            }
        }

        // Starts the record of what the slot was made from, with its own file. Called before an import, for a save during
        // it to count as a change, and even when the import fails, so a failed one isn't tried again until it changes.
        static void RecordFiles(Slot& slot, const AssetSource& source)
        {
            std::error_code error;
            slot.Files.clear();

            if (!source.File.empty())
                slot.Files.emplace_back(source.File, std::filesystem::last_write_time(source.File, error));
        }

        // Adds the other files the import read, unless they are recorded already, as then their time is from before
        static void AddDependencies(Slot& slot, ImportContext& ctx)
        {
            std::error_code error;

            for (std::filesystem::path& dependency : ctx.Dependencies)
            {
                if (std::ranges::find(slot.Files, dependency, &std::pair<std::filesystem::path, std::filesystem::file_time_type>::first) != slot.Files.end())
                    continue;

                const std::filesystem::file_time_type time = std::filesystem::last_write_time(dependency, error);
                slot.Files.emplace_back(std::move(dependency), time);
            }
        }
    private:
        // Node based, so a slot stays where it is while loading one asset loads others
        std::unordered_map<AssetID, Slot> m_slots;
    };
}
