#pragma once
#include <algorithm>
#include <concepts>
#include <cstdint>
#include <deque>
#include <functional>
#include <memory>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

#include "crimson/assets/asset_id.hpp"
#include "crimson/core/log.hpp"
#include "crimson/reflection/any_value.hpp"
#include "crimson/reflection/type_info.hpp"

namespace crimson
{
    // What changed in the assets of one type since a reader last took them, by id
    template <typename T>
    struct AssetChanges
    {
        std::vector<TypedAssetID<T>> Added;   // stored for the first time
        std::vector<TypedAssetID<T>> Changed; // stored again, or edited
        std::vector<TypedAssetID<T>> Removed; // gone, so Find gives nothing for them
    };

    enum class AssetChangeKind
    {
        Added,
        Changed,
        Removed
    };

    // One entry of a store's log, numbered in the order they happened
    struct AssetChangeEntry
    {
        uint64_t Sequence = 0;
        AssetID Id;
        AssetChangeKind Kind = AssetChangeKind::Added;
    };

    // What a store did, for each reader to follow at its own pace. It keeps an entry only until every reader has passed it,
    // and none while it has no readers, so what nobody follows doesn't pile up.
    class AssetChangeLog
    {
    public:
        // Where a reader is: the last entry it has seen
        struct Cursor
        {
            uint64_t Seen = 0;
        };

        [[nodiscard]] std::shared_ptr<Cursor> Follow()
        {
            auto cursor = std::make_shared<Cursor>();
            cursor->Seen = m_sequence;
            m_readers.push_back(cursor);
            return cursor;
        }

        void Record(AssetID id, AssetChangeKind kind)
        {
            Trim();
            ++m_sequence;

            if (!m_readers.empty())
                m_changes.push_back({ m_sequence, id, kind });
        }

        // What happened after the cursor, which moves to the end
        [[nodiscard]] std::vector<AssetChangeEntry> Advance(Cursor& cursor)
        {
            std::vector<AssetChangeEntry> taken;

            for (const AssetChangeEntry& change : m_changes)
            {
                if (change.Sequence > cursor.Seen)
                    taken.push_back(change);
            }

            cursor.Seen = m_sequence;
            Trim();
            return taken;
        }

        // How many entries wait for a reader
        [[nodiscard]] size_t Size() const { return m_changes.size(); }
    private:
        // Forgets the readers that are gone, and the entries all the others have passed
        void Trim()
        {
            std::erase_if(m_readers, [](const std::weak_ptr<Cursor>& reader) { return reader.expired(); });

            uint64_t passed = m_sequence;
            for (const std::weak_ptr<Cursor>& reader : m_readers)
                passed = std::min(passed, reader.lock()->Seen);

            while (!m_changes.empty() && m_changes.front().Sequence <= passed)
                m_changes.pop_front();
        }

        std::deque<AssetChangeEntry> m_changes;
        std::vector<std::weak_ptr<Cursor>> m_readers;
        uint64_t m_sequence = 0;
    };

    // The assets of one type, found by id. The manager keeps one for each type that is registered, made as the type says
    // it is, so a type that is only data, like a script's, can keep them its own way. Only here is a type erased.
    class AssetStore
    {
    public:
        virtual ~AssetStore() = default;

        [[nodiscard]] virtual const TypeInfo& Type() const = 0;
        [[nodiscard]] virtual bool Contains(AssetID id) const = 0;

        // The asset, which is empty if there is none
        [[nodiscard]] virtual ConstAnyPtr Find(AssetID id) const = 0;

        // Changes the asset through a pointer that lasts for the call, if there is one, which logs it as changed
        virtual void Patch(AssetID id, const std::function<void(MutAnyPtr asset)>& change) = 0;

        // Takes the value, which is logged and refused, with nothing taken, if it is of another type
        virtual bool Insert(AssetID id, AnyValue&& value) = 0;
        virtual bool Erase(AssetID id) = 0;
    };

    template <typename T>
    class AssetChangeReader;

    // The store of a C++ type, which code that knows the type uses through Get, Patch and Put. Each change is logged, for
    // the readers made by Follow to take.
    template <typename T>
    class TypedAssetStore final : public AssetStore
    {
    public:
        [[nodiscard]] const TypeInfo& Type() const override { return TypeOf<T>(); }
        [[nodiscard]] bool Contains(AssetID id) const override { return m_assets.contains(id); }

        [[nodiscard]] ConstAnyPtr Find(AssetID id) const override { return Get(id); }

        void Patch(AssetID id, const std::function<void(MutAnyPtr asset)>& change) override
        {
            if (T* asset = Mutable(id))
            {
                change(asset);
                m_log.Record(id, AssetChangeKind::Changed);
            }
        }

        bool Insert(AssetID id, AnyValue&& value) override
        {
            T* typed = value.TryAs<T>();
            if (!typed)
            {
                LOG_ERROR("[Assets] A {} can't be put in the assets of type {}", value.Type() ? value.Type()->Name : "value with no type", TypeOf<T>().Name);
                return false;
            }

            Put(id, std::move(*typed));
            return true;
        }

        bool Erase(AssetID id) override
        {
            if (m_assets.erase(id) == 0)
                return false;

            m_log.Record(id, AssetChangeKind::Removed);
            return true;
        }

        [[nodiscard]] const T* Get(AssetID id) const
        {
            const auto found = m_assets.find(id);
            return found != m_assets.end() ? &found->second : nullptr;
        }

        // Changes the asset, if there is one, which logs it as changed. Returns whether there was.
        template <typename F>
            requires std::invocable<F, T&>
        bool Patch(AssetID id, F&& change)
        {
            T* asset = Mutable(id);
            if (!asset)
                return false;

            std::forward<F>(change)(*asset);
            m_log.Record(id, AssetChangeKind::Changed);
            return true;
        }

        // Stores the asset, which logs it as added, or as changed if it replaces one
        void Put(AssetID id, T value)
        {
            const bool existed = m_assets.contains(id);
            m_assets.insert_or_assign(id, std::move(value));
            m_log.Record(id, existed ? AssetChangeKind::Changed : AssetChangeKind::Added);
        }

        // Every id there is, in the order of their bytes
        [[nodiscard]] std::vector<AssetID> Ids() const
        {
            std::vector<AssetID> ids;
            ids.reserve(m_assets.size());

            for (const auto& [id, asset] : m_assets)
                ids.push_back(id);

            std::ranges::sort(ids, {}, [](AssetID id) { return id.Bytes; });
            return ids;
        }

        // A reader of the changes from now on, whose first Take gives what is stored now as added
        [[nodiscard]] AssetChangeReader<T> Follow() { return AssetChangeReader<T>(m_log, Ids()); }

        // How many log entries wait for a reader
        [[nodiscard]] size_t PendingChanges() const { return m_log.Size(); }
    private:
        [[nodiscard]] T* Mutable(AssetID id)
        {
            const auto found = m_assets.find(id);
            return found != m_assets.end() ? &found->second : nullptr;
        }

        std::unordered_map<AssetID, T> m_assets;
        AssetChangeLog m_log;
    };

    // Follows a log of the assets of one type from where it was made, at its own pace: each reader takes what happened
    // since it last did, whoever else reads. The first Take gives the assets there were when it was made as added, as the
    // reader has seen none. Made only by a store (Follow) and the manager (ReadImports), whose logs hold only ids of the
    // type, and the log has to outlive it.
    template <typename T>
    class AssetChangeReader
    {
    public:
        AssetChangeReader(AssetChangeReader&&) noexcept = default;
        AssetChangeReader& operator=(AssetChangeReader&&) noexcept = default;

        AssetChangeReader(const AssetChangeReader&) = delete;
        AssetChangeReader& operator=(const AssetChangeReader&) = delete;

        // What changed since the last call, as a change that was undone by another counts once: an asset that was removed
        // and is back is changed, and one added and then removed is only removed.
        [[nodiscard]] AssetChanges<T> Take()
        {
            // Empty after the first Take
            const std::vector<AssetID> existing = std::exchange(m_existing, {});

            std::unordered_set<AssetID> added(existing.begin(), existing.end());
            std::unordered_set<AssetID> changed;
            std::unordered_set<AssetID> removed;

            for (const AssetChangeEntry& change : m_log->Advance(*m_cursor))
            {
                switch (change.Kind)
                {
                case AssetChangeKind::Added:
                    // Removed and back before anyone looked is a change, not a new asset
                    if (removed.erase(change.Id))
                        changed.insert(change.Id);
                    else
                        added.insert(change.Id);
                    break;
                case AssetChangeKind::Changed:
                    if (!added.contains(change.Id))
                        changed.insert(change.Id);
                    break;
                case AssetChangeKind::Removed:
                    added.erase(change.Id);
                    changed.erase(change.Id);
                    removed.insert(change.Id);
                    break;
                }
            }

            // The same order every time, whatever order the sets keep them in
            const auto typed = [](const std::unordered_set<AssetID>& ids)
            {
                std::vector<TypedAssetID<T>> result;
                result.reserve(ids.size());

                for (const AssetID id : ids)
                    result.push_back(TypedAssetID<T>(id));

                std::ranges::sort(result, {}, [](TypedAssetID<T> id) { return AssetID(id).Bytes; });
                return result;
            };

            return { typed(added), typed(changed), typed(removed) };
        }
    private:
        friend class TypedAssetStore<T>;
        friend class AssetManager;

        AssetChangeReader(AssetChangeLog& log, std::vector<AssetID> existing) : m_log(&log), m_cursor(log.Follow()), m_existing(std::move(existing)) {}

        AssetChangeLog* m_log;
        std::shared_ptr<AssetChangeLog::Cursor> m_cursor;
        std::vector<AssetID> m_existing; // what there was when it was made, for the first Take
    };
}
