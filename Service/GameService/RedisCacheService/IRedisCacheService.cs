using StackExchange.Redis;

public interface IRedisCacheService
{
    Task SetAddAsync(string key, string value, TimeSpan expiry);
    Task SetRemoveAsync(string key, string value);
    Task<RedisValue[]> SetMembersAsync(string key);
    Task StringSetAsync(string key, string value, TimeSpan expiry);
    Task<string?> GetAsync(string key);
    Task HashSetAsync(string key, HashEntry[] hashFields, TimeSpan expiry);
    Task<HashEntry[]> HashGetAllAsync(string key);
    Task ListRightPushAsync(string key, string value, TimeSpan expiry);
    Task<RedisValue[]> ListRangeAsync(string key, long start, long stop);
    Task<bool> KeyExistsAsync(string key);
    Task KeyExpireAsync(string key, TimeSpan expiry);
}
