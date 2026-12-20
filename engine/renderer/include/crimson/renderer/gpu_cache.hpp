#pragma once
#include <concepts>
#include <optional>
#include <span>
#include <type_traits>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <variant>
#include <vector>

#include "crimson/renderer/resource_manager.hpp"

namespace crimson
{
    // What tells a GpuCache which keys were added, changed and removed since it last asked
    template <typename Source, typename Key>
    concept GpuChangeSource = requires(Source& source)
    {
        { source.Take().Added } -> std::convertible_to<const std::vector<Key>&>;
        { source.Take().Changed } -> std::convertible_to<const std::vector<Key>&>;
        { source.Take().Removed } -> std::convertible_to<const std::vector<Key>&>;
    };

    namespace gpu_cache_detail
    {
        template <typename Traits>
        concept SourceFits = !requires { typename Traits::ChangeSource; } || GpuChangeSource<typename Traits::ChangeSource, typename Traits::Key>;

        // The optional hooks, each as GpuCache calls it
        template <typename Traits>
        concept HasUpdate = requires(typename Traits::Context& context, typename Traits::Resource& resource, const typename Traits::Key& key)
        {
            { Traits::Update(context, resource, key) } -> std::same_as<bool>;
        };

        template <typename Traits>
        concept HasDependencies = requires(typename Traits::Context& context, const typename Traits::Key& key)
        {
            typename Traits::Dependency;
            Traits::ForEachDependency(context, key, [](const typename Traits::Dependency&) {});
        };

        template <typename Traits>
        concept HasDependencyReplaced = HasDependencies<Traits> &&
            requires(typename Traits::Context& context, typename Traits::Resource& resource, const typename Traits::Key& key,
                     const typename Traits::Dependency& dependency)
        {
            { Traits::DependencyReplaced(context, resource, key, dependency) } -> std::same_as<bool>;
        };

        template <typename Traits>
        concept HasDropped = requires(typename Traits::Context& context, const typename Traits::Key& key)
        {
            Traits::Dropped(context, key);
        };

        template <typename Traits>
        struct DependencyOf { using Type = std::monostate; };

        template <typename Traits>
            requires requires { typename Traits::Dependency; }
        struct DependencyOf<Traits> { using Type = typename Traits::Dependency; };

        template <typename Traits>
        struct SourceOf { using Type = std::monostate; };

        template <typename Traits>
            requires requires { typename Traits::ChangeSource; }
        struct SourceOf<Traits> { using Type = typename Traits::ChangeSource; };

        template <typename Traits>
        constexpr bool OnRequest()
        {
            if constexpr (requires { Traits::kOnRequest; })
                return Traits::kOnRequest;
            else
                return false;
        }
    }

    // What a GpuCache needs of its traits, which say how one kind of thing is made on the GPU:
    //   Key, Resource, Context      what it is found by, what the GPU copy is, and what making it needs to know
    //   Upload(context, key)        makes the copy, or nothing if it can't be, which the traits log
    //   Destroy(gpu, resource)      frees it
    // and, each of them optional:
    //   kOnRequest                  true makes the cache upload only the keys that were asked for with Request
    //   ChangeSource                what tells which keys were added, changed and removed (see GpuChangeSource). Without
    //                               one, only Request uploads.
    //   Update(context, resource, key) -> bool
    //                               brings the copy up to what the key is now in place, or says false for it to be made again
    //   Dependency, ForEachDependency(context, key, fn(dependency))
    //                               what the copy is made from besides the key, such as a material's shader, which are what
    //                               Sync is told were replaced
    //   DependencyReplaced(context, resource, key, dependency) -> bool
    //                               brings the copy up to the dependency's new copy in place, or says false for it to be made
    //                               again. Without it, any replaced dependency makes it again.
    //   Dropped(context, key)       a key that is gone, for what the traits keep about it, such as what it warned about
    // A hook that is declared but can't be called as above fails to compile in GpuCache, rather than being skipped.
    template <typename Traits>
    concept GpuCacheTraits = requires(const typename Traits::Context& context, const typename Traits::Key& key, GpuResourceManager& gpu,
                                      const typename Traits::Resource& resource)
    {
        { Traits::Upload(context, key) } -> std::same_as<std::optional<typename Traits::Resource>>;
        Traits::Destroy(gpu, resource);
    } && gpu_cache_detail::SourceFits<Traits>;

    // The GPU copies of things that are made from something else, found by their key. It is what keeps them in step with
    // what they are made from: a change to a key makes its copy again, or updates it in place if the traits can, and a
    // key that is gone has its copy retired. Only Sync makes or retires anything, so it is the one place that has to run
    // between frames.
    //
    // A copy that is made again is not destroyed at once: it waits in the retired ones until DestroyRetired, so whatever
    // was made from it can be updated first. A key that didn't upload is tried again when one of its dependencies is
    // replaced, and when it changes.
    //
    // It is for one thread, and the resource manager has to outlive it. It destroys everything it holds when it goes.
    template <GpuCacheTraits Traits>
    class GpuCache
    {
        static_assert(!requires { &Traits::Update; } || gpu_cache_detail::HasUpdate<Traits>,
                      "Update has to be static bool Update(const Context&, Resource&, const Key&)");
        static_assert(!requires { typename Traits::Dependency; } || gpu_cache_detail::HasDependencies<Traits>,
                      "a Dependency needs static void ForEachDependency(const Context&, const Key&, F&& each)");
        static_assert(!requires { &Traits::DependencyReplaced; } || gpu_cache_detail::HasDependencyReplaced<Traits>,
                      "DependencyReplaced has to be static bool DependencyReplaced(const Context&, Resource&, const Key&, const Dependency&), with a Dependency");
        static_assert(!requires { &Traits::Dropped; } || gpu_cache_detail::HasDropped<Traits>,
                      "Dropped has to be static void Dropped(const Context&, const Key&)");
    public:
        using Key = typename Traits::Key;
        using Resource = typename Traits::Resource;
        using Context = typename Traits::Context;
        using Dependency = typename gpu_cache_detail::DependencyOf<Traits>::Type;
        using ChangeSource = typename gpu_cache_detail::SourceOf<Traits>::Type;

        static constexpr bool kOnRequest = gpu_cache_detail::OnRequest<Traits>();

        GpuCache(GpuResourceManager& gpu, Context context, ChangeSource source = {})
            : m_gpu(gpu), m_context(std::move(context)), m_source(std::move(source))
        {
        }

        ~GpuCache()
        {
            DestroyRetired();

            for (const auto& [key, resource] : m_entries)
                Traits::Destroy(m_gpu, resource);
        }

        GpuCache(const GpuCache&) = delete;
        GpuCache& operator=(const GpuCache&) = delete;

        // Takes what changed, and makes, updates and retires the copies for it. replacedDependencies are what the copies are
        // made from that was replaced since the last Sync, which is what the caches they come from gave as Replaced.
        void Sync(std::span<const Dependency> replacedDependencies = {})
        {
            m_replaced.clear();
            std::unordered_set<Key> remade;

            auto changes = TakeChanges();

            for (const Key& key : changes.Removed)
                Drop(key);

            ReplaceDependents(replacedDependencies, remade);

            for (const std::vector<Key>* keys : { &changes.Added, &changes.Changed })
            {
                for (const Key& key : *keys)
                    Refresh(key, remade);
            }

            if constexpr (kOnRequest)
            {
                std::unordered_set<Key> requested = std::exchange(m_requested, {});

                for (const Key& key : requested)
                {
                    if (!remade.contains(key) && !m_entries.contains(key) && !m_failed.contains(key))
                        Replace(key, remade);
                }
            }
        }

        // Asks for the key to be uploaded by the next Sync, if there is no copy of it and it didn't fail. Asking again is
        // free, so the code that draws can ask every frame.
        void Request(const Key& key)
            requires (kOnRequest)
        {
            if (!m_entries.contains(key) && !m_failed.contains(key))
                m_requested.insert(key);
        }

        // The copy, or null while there is none, which is until the Sync after it was made, and when it failed. Valid until the next Sync.
        [[nodiscard]] const Resource* Find(const Key& key) const
        {
            const auto found = m_entries.find(key);
            return found != m_entries.end() ? &found->second : nullptr;
        }

        // Whether the last try to make the copy of the key failed, which is when asking for it again is no use until it changes
        [[nodiscard]] bool Failed(const Key& key) const { return m_failed.contains(key); }

        // The keys whose copy was made, made again or retired by the last Sync, which a cache that makes its own from
        // them is told. A copy that was only updated in place isn't one.
        [[nodiscard]] std::span<const Key> Replaced() const { return m_replaced; }

        // Retires the key's copy, and forgets that it was asked for or failed
        void Forget(const Key& key)
        {
            Drop(key);
        }

        // Destroys what Sync retired. Apart from Sync as what the retired ones were used by has to be updated first.
        void DestroyRetired()
        {
            for (const Resource& resource : m_retired)
                Traits::Destroy(m_gpu, resource);

            m_retired.clear();
        }

        [[nodiscard]] size_t Count() const { return m_entries.size(); }
    private:
        // What a cache without a change source takes
        struct NoChanges
        {
            std::vector<Key> Added;
            std::vector<Key> Changed;
            std::vector<Key> Removed;
        };

        auto TakeChanges()
        {
            if constexpr (std::is_same_v<ChangeSource, std::monostate>)
                return NoChanges{};
            else
                return m_source.Take();
        }

        // A key that is gone: its copy goes, and nothing is waiting for it
        void Drop(const Key& key)
        {
            if (const auto found = m_entries.find(key); found != m_entries.end())
            {
                m_retired.push_back(std::move(found->second));
                m_entries.erase(found);
            }

            m_failed.erase(key);
            m_requested.erase(key);
            m_replaced.push_back(key);

            if constexpr (gpu_cache_detail::HasDropped<Traits>)
                Traits::Dropped(m_context, key);
        }

        // Makes the copy again from what the key is now, and retires the old one
        void Replace(const Key& key, std::unordered_set<Key>& remade)
        {
            std::optional<Resource> made = Traits::Upload(m_context, key);

            if (const auto found = m_entries.find(key); found != m_entries.end())
            {
                m_retired.push_back(std::move(found->second));
                m_entries.erase(found);
            }

            if (made)
            {
                m_entries.emplace(key, std::move(*made));
                m_failed.erase(key);
            }
            else
            {
                m_failed.insert(key);
            }

            m_replaced.push_back(key);
            remade.insert(key);
        }

        // A key that was added or changed
        void Refresh(const Key& key, std::unordered_set<Key>& remade)
        {
            if (remade.contains(key))
                return;

            // What isn't asked for isn't made, unless it is there to be kept up to date
            if constexpr (kOnRequest)
            {
                if (!m_entries.contains(key) && !m_failed.contains(key))
                    return;
            }

            if constexpr (gpu_cache_detail::HasUpdate<Traits>)
            {
                if (const auto found = m_entries.find(key); found != m_entries.end() && Traits::Update(m_context, found->second, key))
                    return;
            }

            Replace(key, remade);
        }

        // The copies made from what was replaced follow it, in place if they can
        void ReplaceDependents(std::span<const Dependency> replacedDependencies, std::unordered_set<Key>& remade)
        {
            if constexpr (gpu_cache_detail::HasDependencies<Traits>)
            {
                if (replacedDependencies.empty())
                    return;

                const std::unordered_set<Dependency> replaced(replacedDependencies.begin(), replacedDependencies.end());
                std::vector<Key> affected;

                const auto affects = [&](const Key& key)
                {
                    bool uses = false;
                    Traits::ForEachDependency(m_context, key, [&](const Dependency& dependency) { uses = uses || replaced.contains(dependency); });
                    return uses;
                };

                for (const auto& [key, resource] : m_entries)
                {
                    if (affects(key))
                        affected.push_back(key);
                }

                for (const Key& key : m_failed)
                {
                    if (affects(key))
                        affected.push_back(key);
                }

                for (const Key& key : affected)
                {
                    if (remade.contains(key))
                        continue;

                    const auto found = m_entries.find(key);
                    bool followed = found != m_entries.end();

                    if constexpr (gpu_cache_detail::HasDependencyReplaced<Traits>)
                    {
                        if (followed)
                        {
                            Traits::ForEachDependency(m_context, key, [&](const Dependency& dependency)
                            {
                                if (followed && replaced.contains(dependency))
                                    followed = Traits::DependencyReplaced(m_context, found->second, key, dependency);
                            });
                        }
                    }
                    else
                    {
                        followed = false;
                    }

                    if (!followed)
                        Replace(key, remade);
                }
            }
        }

        GpuResourceManager& m_gpu;
        Context m_context;
        ChangeSource m_source;

        std::unordered_map<Key, Resource> m_entries;
        std::unordered_set<Key> m_failed;    // asked for or changed, and didn't upload
        std::unordered_set<Key> m_requested; // for the next Sync
        std::vector<Resource> m_retired;
        std::vector<Key> m_replaced;
    };
}
