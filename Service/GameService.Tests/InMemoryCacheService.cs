using StackExchange.Redis;

namespace GameService.Tests;

internal class InMemoryCacheService : IRedisCacheService
{
    private readonly Dictionary<string, object> _values = new();

    // The last expiry applied to each key.
    public Dictionary<string, TimeSpan> Expiries { get; } = new();

    // Simulates Redis dropping a key when its TTL runs out.
    public void Expire(string key) => _values.Remove(key);

    private T GetOrAdd<T>(string key) where T : new()
    {
        if (!_values.TryGetValue(key, out var value))
            _values[key] = value = new T();
        return (T)value;
    }

    private T? Find<T>(string key) where T : class => _values.GetValueOrDefault(key) as T;

    public Task SetAddAsync(string key, string value, TimeSpan expiry)
    {
        GetOrAdd<HashSet<string>>(key).Add(value);
        return KeyExpireAsync(key, expiry);
    }

    public Task SetRemoveAsync(string key, string value)
    {
        Find<HashSet<string>>(key)?.Remove(value);
        return Task.CompletedTask;
    }

    public Task<RedisValue[]> SetMembersAsync(string key) =>
        Task.FromResult(Find<HashSet<string>>(key)?.Select(v => (RedisValue)v).ToArray() ?? []);

    public Task StringSetAsync(string key, string value, TimeSpan expiry)
    {
        _values[key] = value;
        return KeyExpireAsync(key, expiry);
    }

    public Task<string?> GetAsync(string key) => Task.FromResult(Find<string>(key));

    public Task HashSetAsync(string key, HashEntry[] hashFields, TimeSpan expiry)
    {
        _values[key] = hashFields;
        return KeyExpireAsync(key, expiry);
    }

    public Task<HashEntry[]> HashGetAllAsync(string key) => Task.FromResult(Find<HashEntry[]>(key) ?? []);

    public Task ListRightPushAsync(string key, string value, TimeSpan expiry)
    {
        GetOrAdd<List<string>>(key).Add(value);
        return KeyExpireAsync(key, expiry);
    }

    // Only the full range (0, -1) is used by the service.
    public Task<RedisValue[]> ListRangeAsync(string key, long start, long stop) =>
        Task.FromResult(Find<List<string>>(key)?.Select(v => (RedisValue)v).ToArray() ?? []);

    public Task<bool> KeyExistsAsync(string key) => Task.FromResult(_values.ContainsKey(key));

    public Task KeyExpireAsync(string key, TimeSpan expiry)
    {
        Expiries[key] = expiry;
        return Task.CompletedTask;
    }
}
