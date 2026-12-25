using GameService;
using StackExchange.Redis;
var builder = WebApplication.CreateBuilder(args);

// Add services to the container.

builder.Services.AddControllers()
.AddJsonOptions(options =>
{
    // This will use the property names as defined in the C# model
    options.JsonSerializerOptions.PropertyNamingPolicy = null;
});
// Learn more about configuring OpenAPI at https://aka.ms/aspnet/openapi
builder.Services.AddOpenApi();

// Connect on first use, so a Redis that is down fails requests instead of stopping the service.
var redisConnection = builder.Configuration.GetConnectionString("Redis") ?? "localhost:6379";
builder.Services.AddSingleton<IConnectionMultiplexer>(
    _ => ConnectionMultiplexer.Connect(redisConnection));

builder.Services.Configure<SessionStoreOptions>(builder.Configuration.GetSection("SessionStore"));
builder.Services.AddScoped<IRedisCacheService, RedisCacheService>();
var app = builder.Build();

// Configure the HTTP request pipeline.
if (app.Environment.IsDevelopment())
{
    app.MapOpenApi();
}

// Redirecting is only possible when there is an HTTPS endpoint to redirect to.
var hasHttps = (app.Configuration["urls"]?.Contains("https://") ?? false)
    || app.Configuration["https_port"] != null
    || app.Configuration["https_ports"] != null;
if (hasHttps)
{
    app.UseHttpsRedirection();
}

app.UseAuthorization();

app.MapControllers();

app.Run();
