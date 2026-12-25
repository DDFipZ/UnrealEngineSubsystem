using StackExchange.Redis;

internal class RedisCacheService : IRedisCacheService
{
    private readonly IDatabase _cache;

    public RedisCacheService(IConnectionMultiplexer redis)
    {
        _cache = redis.GetDatabase();
    }

    public async Task SetAddAsync(string key, string value, TimeSpan expiry)
    {
        await _cache.SetAddAsync(key, value);
        await _cache.KeyExpireAsync(key, expiry);
    }

    public Task SetRemoveAsync(string key, string value) => _cache.SetRemoveAsync(key, value);

    public Task<RedisValue[]> SetMembersAsync(string key) => _cache.SetMembersAsync(key);

    public Task StringSetAsync(string key, string value, TimeSpan expiry) =>
        _cache.StringSetAsync(key, value, expiry);

    public async Task<string?> GetAsync(string key) => await _cache.StringGetAsync(key);

    public async Task HashSetAsync(string key, HashEntry[] hashFields, TimeSpan expiry)
    {
        await _cache.HashSetAsync(key, hashFields);
        await _cache.KeyExpireAsync(key, expiry);
    }

    public Task<HashEntry[]> HashGetAllAsync(string key) => _cache.HashGetAllAsync(key);

    public async Task ListRightPushAsync(string key, string value, TimeSpan expiry)
    {
        await _cache.ListRightPushAsync(key, value);
        await _cache.KeyExpireAsync(key, expiry);
    }

    public Task<RedisValue[]> ListRangeAsync(string key, long start, long stop) =>
        _cache.ListRangeAsync(key, start, stop);

    public Task<bool> KeyExistsAsync(string key) => _cache.KeyExistsAsync(key);

    public Task KeyExpireAsync(string key, TimeSpan expiry) => _cache.KeyExpireAsync(key, expiry);
}
