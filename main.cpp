#include <SDL.h>
#include <GL/gl.h>
#include <GL/glu.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <chrono>
#include <cstdint>
#include <exception>
#include <iomanip>
#include <iostream>
#include <memory>
#include <random>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

constexpr int kWorldSize = 128;
constexpr int kWorldHeight = 64;
constexpr int kChunkSize = 16;
constexpr int kWorldGrowth = 64;
constexpr float kPi = 3.14159265358979323846f;
constexpr float kWaterLevel = 12.0f;
constexpr float kMaxAirSeconds = 15.0f;
constexpr float kMaxHealth = 100.0f;
constexpr float kDayLengthSeconds = 240.0f;

struct Vec3 {
    float x;
    float y;
    float z;
};

struct Tree {
    float x;
    float z;
    float height;
    float canopySize;
};

struct Viewport {
    int x;
    int y;
    int width;
    int height;
};

Viewport calculateViewport(int windowWidth, int windowHeight) {
    if (windowWidth <= 0 || windowHeight <= 0) {
        return {0, 0, 0, 0};
    }
    Viewport viewport{0, 0, windowWidth, windowHeight};
    if (windowWidth * 3 > windowHeight * 4) {
        viewport.width = windowHeight * 4 / 3;
        viewport.x = (windowWidth - viewport.width) / 2;
    } else {
        viewport.height = windowWidth * 3 / 4;
        viewport.y = (windowHeight - viewport.height) / 2;
    }
    return viewport;
}

Vec3 windowToViewport(int mouseX, int mouseY, int windowWidth, int windowHeight,
                      int drawableWidth, int drawableHeight,
                      const Viewport& viewport) {
    const float pixelX =
        static_cast<float>(mouseX) * drawableWidth /
        static_cast<float>(std::max(windowWidth, 1));
    const float pixelY =
        static_cast<float>(mouseY) * drawableHeight /
        static_cast<float>(std::max(windowHeight, 1));
    const float viewportTop =
        static_cast<float>(drawableHeight - viewport.y - viewport.height);
    return {pixelX - static_cast<float>(viewport.x),
            pixelY - viewportTop, 0.0f};
}

void drawHealthMeter(int width, int height, float health) {
    if (width <= 0 || height <= 0) {
        return;
    }
    constexpr float meterWidth = 220.0f;
    constexpr float meterHeight = 15.0f;
    constexpr float left = 24.0f;
    constexpr float top = 26.0f;
    const float fraction = std::clamp(health / kMaxHealth, 0.0f, 1.0f);

    glMatrixMode(GL_PROJECTION);
    glPushMatrix();
    glLoadIdentity();
    glOrtho(0.0, width, height, 0.0, -1.0, 1.0);
    glMatrixMode(GL_MODELVIEW);
    glPushMatrix();
    glLoadIdentity();
    glDisable(GL_LIGHTING);
    glDisable(GL_DEPTH_TEST);
    glColor4f(0.02f, 0.04f, 0.06f, 0.82f);
    glBegin(GL_QUADS);
    glVertex2f(left - 3.0f, top - 3.0f);
    glVertex2f(left + meterWidth + 3.0f, top - 3.0f);
    glVertex2f(left + meterWidth + 3.0f, top + meterHeight + 3.0f);
    glVertex2f(left - 3.0f, top + meterHeight + 3.0f);
    glEnd();
    glColor3f(0.23f, 0.10f, 0.12f);
    glBegin(GL_QUADS);
    glVertex2f(left, top);
    glVertex2f(left + meterWidth, top);
    glVertex2f(left + meterWidth, top + meterHeight);
    glVertex2f(left, top + meterHeight);
    glEnd();
    glColor3f(0.82f, 0.18f, 0.20f);
    glBegin(GL_QUADS);
    glVertex2f(left, top);
    glVertex2f(left + meterWidth * fraction, top);
    glVertex2f(left + meterWidth * fraction, top + meterHeight);
    glVertex2f(left, top + meterHeight);
    glEnd();
    glEnable(GL_DEPTH_TEST);
    glEnable(GL_LIGHTING);
    glMatrixMode(GL_MODELVIEW);
    glPopMatrix();
    glMatrixMode(GL_PROJECTION);
    glPopMatrix();
    glMatrixMode(GL_MODELVIEW);
}

float smoothStep(float value) {
    return value * value * (3.0f - 2.0f * value);
}

std::uint32_t hashCoordinates(int x, int y, int z, std::uint32_t seed) {
    std::uint32_t value = seed;
    value ^= static_cast<std::uint32_t>(x) * 0x8da6b343u;
    value ^= static_cast<std::uint32_t>(y) * 0xd8163841u;
    value ^= static_cast<std::uint32_t>(z) * 0xcb1ab31fu;
    value ^= value >> 16;
    value *= 0x7feb352du;
    value ^= value >> 15;
    value *= 0x846ca68bu;
    value ^= value >> 16;
    return value;
}

float latticeNoise(int x, int y, int z, std::uint32_t seed) {
    return static_cast<float>(hashCoordinates(x, y, z, seed) & 0x00ffffffu) /
           static_cast<float>(0x01000000u);
}

float smoothNoise3D(float x, float y, float z, int scale, std::uint32_t seed) {
    const float gx = x / scale;
    const float gy = y / scale;
    const float gz = z / scale;
    const int x0 = static_cast<int>(std::floor(gx));
    const int y0 = static_cast<int>(std::floor(gy));
    const int z0 = static_cast<int>(std::floor(gz));
    const float tx = smoothStep(gx - static_cast<float>(x0));
    const float ty = smoothStep(gy - static_cast<float>(y0));
    const float tz = smoothStep(gz - static_cast<float>(z0));
    const auto mix = [](float a, float b, float t) {
        return a + (b - a) * t;
    };
    const float c00 = mix(latticeNoise(x0, y0, z0, seed),
                          latticeNoise(x0 + 1, y0, z0, seed), tx);
    const float c10 = mix(latticeNoise(x0, y0 + 1, z0, seed),
                          latticeNoise(x0 + 1, y0 + 1, z0, seed), tx);
    const float c01 = mix(latticeNoise(x0, y0, z0 + 1, seed),
                          latticeNoise(x0 + 1, y0, z0 + 1, seed), tx);
    const float c11 = mix(latticeNoise(x0, y0 + 1, z0 + 1, seed),
                          latticeNoise(x0 + 1, y0 + 1, z0 + 1, seed), tx);
    return mix(mix(c00, c10, ty), mix(c01, c11, ty), tz);
}

class World {
public:
    explicit World(std::uint32_t seed)
        : seed_(seed),
          heights_(static_cast<std::size_t>(kWorldSize) * kWorldSize),
          solid_(static_cast<std::size_t>(kWorldSize) * kWorldSize * kWorldHeight),
          chunkLists_(chunkCount(kWorldSize, kWorldSize), 0) {
        for (int z = 0; z < depth_; ++z) {
            for (int x = 0; x < width_; ++x) {
                generateColumn(x, z);
            }
        }
        recountSolidBlocks();
        generateTrees();
    }

    ~World() {
        releaseRenderCache();
    }

    std::uint32_t seed() const {
        return seed_;
    }

    int originX() const {
        return originX_;
    }

    int originZ() const {
        return originZ_;
    }

    int width() const {
        return width_;
    }

    int depth() const {
        return depth_;
    }

    int maxX() const {
        return originX_ + width_;
    }

    int maxZ() const {
        return originZ_ + depth_;
    }

    void releaseRenderCache() {
        for (GLuint& list : chunkLists_) {
            if (list != 0) {
                glDeleteLists(list, 1);
                list = 0;
            }
        }
    }

    float surfaceHeight(float x, float z) const {
        const float meshX = std::clamp(x, static_cast<float>(originX_),
                                       static_cast<float>(maxX()));
        const float meshZ = std::clamp(z, static_cast<float>(originZ_),
                                       static_cast<float>(maxZ()));
        const float localMeshX = meshX - static_cast<float>(originX_);
        const float localMeshZ = meshZ - static_cast<float>(originZ_);
        const int cellX = std::clamp(static_cast<int>(std::floor(localMeshX)),
                                     0, width_ - 1);
        const int cellZ = std::clamp(static_cast<int>(std::floor(localMeshZ)),
                                     0, depth_ - 1);
        const int nextX = std::min(cellX + 1, width_);
        const int nextZ = std::min(cellZ + 1, depth_);
        const float tx = std::clamp(localMeshX - static_cast<float>(cellX),
                                    0.0f, 1.0f);
        const float tz = std::clamp(localMeshZ - static_cast<float>(cellZ),
                                    0.0f, 1.0f);
        const float h00 = meshVertexHeight(cellX, cellZ);
        const float h10 = meshVertexHeight(nextX, cellZ);
        const float h01 = meshVertexHeight(cellX, nextZ);
        const float h11 = meshVertexHeight(nextX, nextZ);

        if ((originX_ + cellX + originZ_ + cellZ) % 2 == 0) {
            if (tx >= tz) {
                return h00 * (1.0f - tx) + h10 * (tx - tz) + h11 * tz;
            }
            return h00 * (1.0f - tz) + h11 * tx + h01 * (tz - tx);
        }
        if (tx + tz <= 1.0f) {
            return h00 * (1.0f - tx - tz) + h10 * tx + h01 * tz;
        }
        return h10 * (1.0f - tz) + h01 * (1.0f - tx) +
               h11 * (tx + tz - 1.0f);
    }

    const std::vector<Tree>& trees() const {
        return trees_;
    }

    bool solidAt(int x, int y, int z) const {
        x = localX(x);
        z = localZ(z);
        if (x < 0 || x >= width_ || z < 0 || z >= depth_ ||
            y < 0 || y >= kWorldHeight) {
            return false;
        }
        return solid_[voxelIndex(x, y, z)] != 0;
    }

    bool caveAirAt(int x, int y, int z) const {
        if (y < 0 || y >= kWorldHeight) {
            return false;
        }
        const int columnX = localX(x);
        const int columnZ = localZ(z);
        return columnX >= 0 && columnX < width_ && columnZ >= 0 &&
               columnZ < depth_ && static_cast<float>(y) < heightAt(columnX, columnZ) &&
               !solidAt(x, y, z);
    }

    bool collidesWithPlayer(float x, float y, float z) const {
        constexpr float radius = 0.28f;
        const int minX = static_cast<int>(std::floor(x - radius));
        const int maxX = static_cast<int>(std::floor(x + radius));
        const int minY = static_cast<int>(std::floor(y + 0.08f));
        const int maxY = static_cast<int>(std::floor(y + 1.76f));
        const int minZ = static_cast<int>(std::floor(z - radius));
        const int maxZ = static_cast<int>(std::floor(z + radius));
        for (int blockY = minY; blockY <= maxY; ++blockY) {
            for (int blockZ = minZ; blockZ <= maxZ; ++blockZ) {
                for (int blockX = minX; blockX <= maxX; ++blockX) {
                    if (solidAt(blockX, blockY, blockZ) &&
                        (caveAirAt(blockX - 1, blockY, blockZ) ||
                         caveAirAt(blockX + 1, blockY, blockZ) ||
                         caveAirAt(blockX, blockY - 1, blockZ) ||
                         caveAirAt(blockX, blockY + 1, blockZ) ||
                         caveAirAt(blockX, blockY, blockZ - 1) ||
                         caveAirAt(blockX, blockY, blockZ + 1))) {
                        return true;
                    }
                }
            }
        }
        return false;
    }

    float groundBelow(float x, float z, float y) const {
        const int blockX = std::clamp(localX(x), 0, width_ - 1);
        const int blockZ = std::clamp(localZ(z), 0, depth_ - 1);
        const int startY =
            std::clamp(static_cast<int>(std::floor(y)), 0, kWorldHeight - 1);
        const float meshGround = surfaceHeight(x, z);
        const float feetY = y - 1.0f;
        if (feetY >= meshGround - 1.0f ||
            !caveAirAt(x, static_cast<int>(std::floor(feetY)), z)) {
            return meshGround;
        }
        for (int blockY = startY; blockY >= 0; --blockY) {
            if (solid_[voxelIndex(blockX, blockY, blockZ)] != 0) {
                return static_cast<float>(blockY + 1);
            }
        }
        return 0.0f;
    }

    bool treeCollision(float x, float z, float radius) const {
        for (const Tree& tree : trees_) {
            const float dx = x - tree.x;
            const float dz = z - tree.z;
            const float combinedRadius = radius + 0.38f;
            if (dx * dx + dz * dz < combinedRadius * combinedRadius) {
                return true;
            }
        }
        return false;
    }

    void findSpawn(float& x, float& z) const {
        float bestHeight = -1.0f;
        for (int gridZ = originZ_ + 4; gridZ < maxZ() - 4; gridZ += 2) {
            for (int gridX = originX_ + 4; gridX < maxX() - 4; gridX += 2) {
                const float ground = surfaceHeight(gridX, gridZ);
                if (ground < kWaterLevel + 2.0f || ground <= bestHeight ||
                    treeCollision(static_cast<float>(gridX),
                                  static_cast<float>(gridZ), 0.4f)) {
                    continue;
                }
                bestHeight = ground;
                x = static_cast<float>(gridX) + 0.5f;
                z = static_cast<float>(gridZ) + 0.5f;
            }
        }
    }

    void redrawAround(float centerX, float centerZ, float radius) {
        const int minX = std::max(0, localX(centerX - radius));
        const int maxX = std::min(width_ - 1, localX(centerX + radius));
        const int minZ = std::max(0, localZ(centerZ - radius));
        const int maxZ = std::min(depth_ - 1, localZ(centerZ + radius));
        for (int z = minZ; z <= maxZ; ++z) {
            for (int x = minX; x <= maxX; ++x) {
                generateColumn(x, z);
            }
        }
        recountSolidBlocks();
        generateTrees();
        invalidateChunks(minX, minZ, maxX, maxZ);
        ++redrawCount_;
    }

    void expandNear(float playerX, float playerZ, float viewDistance) {
        constexpr int margin = 8;
        const float threshold = viewDistance + margin;
        const int left = playerX - originX_ < threshold ? kWorldGrowth : 0;
        const int right = maxX() - playerX < threshold ? kWorldGrowth : 0;
        const int north = playerZ - originZ_ < threshold ? kWorldGrowth : 0;
        const int south = maxZ() - playerZ < threshold ? kWorldGrowth : 0;
        if (left == 0 && right == 0 && north == 0 && south == 0) {
            return;
        }

        const int oldWidth = width_;
        const int oldDepth = depth_;
        const int newWidth = oldWidth + left + right;
        const int newDepth = oldDepth + north + south;
        const int oldChunksX = chunksX();
        std::vector<GLuint> expandedLists(chunkCount(newWidth, newDepth), 0);
        const int chunkShiftX = left / kChunkSize;
        const int chunkShiftZ = north / kChunkSize;
        const int newChunksX = chunksX(newWidth);
        for (int chunkZ = 0; chunkZ < chunksZ(); ++chunkZ) {
            for (int chunkX = 0; chunkX < oldChunksX; ++chunkX) {
                const std::size_t oldIndex = chunkIndex(chunkX, chunkZ, oldChunksX);
                const std::size_t newIndex = chunkIndex(
                    chunkX + chunkShiftX, chunkZ + chunkShiftZ, newChunksX);
                expandedLists[newIndex] = chunkLists_[oldIndex];
            }
        }

        std::vector<float> expandedHeights(static_cast<std::size_t>(newWidth) * newDepth);
        std::vector<std::uint8_t> expandedSolid(
            static_cast<std::size_t>(newWidth) * newDepth * kWorldHeight);
        for (int z = 0; z < oldDepth; ++z) {
            for (int x = 0; x < oldWidth; ++x) {
                const int newX = x + left;
                const int newZ = z + north;
                expandedHeights[static_cast<std::size_t>(newZ) * newWidth + newX] =
                    heights_[index(x, z)];
                for (int y = 0; y < kWorldHeight; ++y) {
                    expandedSolid[(static_cast<std::size_t>(y) * newDepth + newZ) *
                                      newWidth +
                                  newX] = solid_[voxelIndex(x, y, z)];
                }
            }
        }
        width_ = newWidth;
        depth_ = newDepth;
        originX_ -= left;
        originZ_ -= north;
        heights_ = std::move(expandedHeights);
        solid_ = std::move(expandedSolid);
        chunkLists_ = std::move(expandedLists);

        for (int z = 0; z < depth_; ++z) {
            for (int x = 0; x < width_; ++x) {
                const bool oldColumn = x >= left && x < left + oldWidth &&
                                       z >= north && z < north + oldDepth;
                if (!oldColumn) {
                    generateColumn(x, z);
                }
            }
        }
        recountSolidBlocks();
        generateTrees();
        for (int chunkZ = 0; chunkZ < chunksZ(); ++chunkZ) {
            if (north > 0 && chunkZ == chunkShiftZ) {
                invalidateChunkRow(chunkZ);
            }
            if (south > 0 && chunkZ == chunkShiftZ + (oldDepth / kChunkSize) - 1) {
                invalidateChunkRow(chunkZ);
            }
        }
        if (left > 0) {
            invalidateChunkColumn(chunkShiftX);
        }
        if (right > 0) {
            invalidateChunkColumn(chunkShiftX + oldChunksX - 1);
        }
    }

    std::size_t memoryBytes() const {
        std::size_t bytes = heights_.capacity() * sizeof(float) +
                            solid_.capacity() * sizeof(std::uint8_t) +
                            trees_.capacity() * sizeof(Tree) +
                            chunkLists_.capacity() * sizeof(GLuint);
        return bytes;
    }

    std::size_t solidBlockCount() const {
        return solidBlockCount_;
    }

    std::size_t caveCellCount() const {
        std::size_t caves = 0;
        for (int z = 0; z < depth_; ++z) {
            for (int x = 0; x < width_; ++x) {
                const int top = static_cast<int>(heightAt(x, z));
                for (int y = 3; y < top; ++y) {
                    if (!solidAt(originX_ + x, y, originZ_ + z)) {
                        ++caves;
                    }
                }
            }
        }
        return caves;
    }

    std::size_t redrawCount() const {
        return redrawCount_;
    }

    void render(float centerX, float centerZ, float renderDistance) {
        const int centerChunkX = std::clamp(
            localX(centerX) / kChunkSize, 0, chunksX() - 1);
        const int centerChunkZ = std::clamp(
            localZ(centerZ) / kChunkSize, 0, chunksZ() - 1);
        const int chunkRadius = static_cast<int>(
            std::ceil(renderDistance / static_cast<float>(kChunkSize))) + 1;
        const int minChunkX = std::max(0, centerChunkX - chunkRadius);
        const int maxChunkX = std::min(chunksX() - 1, centerChunkX + chunkRadius);
        const int minChunkZ = std::max(0, centerChunkZ - chunkRadius);
        const int maxChunkZ = std::min(chunksZ() - 1, centerChunkZ + chunkRadius);
        for (int chunkZ = minChunkZ; chunkZ <= maxChunkZ; ++chunkZ) {
            for (int chunkX = minChunkX; chunkX <= maxChunkX; ++chunkX) {
                const float chunkCenterX =
                    static_cast<float>(originX_ + chunkX * kChunkSize) +
                    static_cast<float>(kChunkSize) * 0.5f;
                const float chunkCenterZ =
                    static_cast<float>(originZ_ + chunkZ * kChunkSize) +
                    static_cast<float>(kChunkSize) * 0.5f;
                const float dx = chunkCenterX - centerX;
                const float dz = chunkCenterZ - centerZ;
                const float chunkReach = renderDistance +
                                         static_cast<float>(kChunkSize) * 0.72f;
                if (dx * dx + dz * dz > chunkReach * chunkReach) {
                    continue;
                }
                const std::size_t listIndex = chunkIndex(chunkX, chunkZ, chunksX());
                if (chunkLists_[listIndex] == 0) {
                    chunkLists_[listIndex] = glGenLists(1);
                    if (chunkLists_[listIndex] == 0) {
                        throw std::runtime_error("Could not allocate terrain display list");
                    }
                    glNewList(chunkLists_[listIndex], GL_COMPILE);
                    renderChunk(chunkX, chunkZ);
                    glEndList();
                }
                glCallList(chunkLists_[listIndex]);
            }
        }
    }

private:
    int width_ = kWorldSize;
    int depth_ = kWorldSize;
    int originX_ = 0;
    int originZ_ = 0;
    std::uint32_t seed_;
    std::vector<float> heights_;
    std::vector<std::uint8_t> solid_;
    std::vector<Tree> trees_;
    std::vector<GLuint> chunkLists_;
    std::size_t redrawCount_ = 0;
    std::size_t solidBlockCount_ = 0;

    int localX(float worldX) const {
        return static_cast<int>(std::floor(worldX)) - originX_;
    }

    int localZ(float worldZ) const {
        return static_cast<int>(std::floor(worldZ)) - originZ_;
    }

    static int chunksX(int width) {
        return (width + kChunkSize - 1) / kChunkSize;
    }

    static int chunkCount(int width, int depth) {
        return chunksX(width) * ((depth + kChunkSize - 1) / kChunkSize);
    }

    int chunksX() const {
        return chunksX(width_);
    }

    int chunksZ() const {
        return (depth_ + kChunkSize - 1) / kChunkSize;
    }

    static std::size_t chunkIndex(int chunkX, int chunkZ, int chunksWide) {
        return static_cast<std::size_t>(chunkZ * chunksWide + chunkX);
    }

    std::size_t index(int x, int z) const {
        return static_cast<std::size_t>(z * width_ + x);
    }

    std::size_t voxelIndex(int x, int y, int z) const {
        return (static_cast<std::size_t>(y) * depth_ + z) * width_ + x;
    }

    float heightAt(int x, int z) const {
        if (x < 0 || x >= width_ || z < 0 || z >= depth_) {
            return 0.0f;
        }
        return heights_[index(x, z)];
    }

    float terrainHeight(int x, int z) const {
        const int worldX = x + originX_;
        const int worldZ = z + originZ_;
        const float continental = sampleNoise(worldX, worldZ, 0);
        const float broad = sampleNoise(worldX, worldZ, 1);
        const float mid = sampleNoise(worldX, worldZ, 2);
        const float land = smoothStep(
            std::clamp((continental - 0.34f) / 0.36f, 0.0f, 1.0f));
        const float seabed = 4.0f + broad * 2.0f + mid * 0.9f;
        const float mountains =
            19.0f + (continental - 0.5f) * 68.0f +
            (broad - 0.5f) * 31.0f + (mid - 0.5f) * 18.0f +
            (sampleNoise(worldX, worldZ, 3) - 0.5f) * 9.0f +
            (sampleNoise(worldX, worldZ, 4) - 0.5f) * 5.0f +
            (sampleNoise(worldX, worldZ, 5) - 0.5f) * 3.0f;
        return std::clamp(seabed * (1.0f - land) + mountains * land,
                          3.0f, static_cast<float>(kWorldHeight - 2));
    }

    void generateColumn(int x, int z) {
        const float height = terrainHeight(x, z);
        heights_[index(x, z)] = height;
        for (int y = 0; y < kWorldHeight; ++y) {
            bool solid = static_cast<float>(y) < height;
            if (solid && y >= 3) {
                const float largeCave =
                    smoothNoise3D(static_cast<float>(x + originX_),
                                  static_cast<float>(y),
                                  static_cast<float>(z + originZ_), 18, seed_);
                const float detailCave =
                    smoothNoise3D(static_cast<float>(x + originX_),
                                  static_cast<float>(y),
                                  static_cast<float>(z + originZ_), 9,
                                  seed_ ^ 0x68bc21ebu);
                const bool nearSurface = static_cast<float>(y) >= height - 2.0f;
                const bool cave = largeCave > (nearSurface ? 0.73f : 0.58f) &&
                                  detailCave > (nearSurface ? 0.61f : 0.50f);
                solid = !cave;
            }
            solid_[voxelIndex(x, y, z)] = solid ? 1 : 0;
        }
    }

    void recountSolidBlocks() {
        solidBlockCount_ = static_cast<std::size_t>(
            std::count(solid_.begin(), solid_.end(), static_cast<std::uint8_t>(1)));
    }

    void generateTrees() {
        trees_.clear();
        for (int z = originZ_ + 3; z < maxZ() - 3; z += 4) {
            for (int x = originX_ + 3; x < maxX() - 3; x += 4) {
                const float chance = latticeNoise(x, 0, z, seed_ ^ 0xa341316cu);
                if (chance > 0.36f) {
                    continue;
                }
                const float ground = surfaceHeight(x, z);
                const float slope = std::abs(ground - surfaceHeight(x + 1, z)) +
                                    std::abs(ground - surfaceHeight(x, z + 1));
                if (ground > kWaterLevel + 1.0f && ground < 40.0f &&
                    slope < 3.0f) {
                    const float jitterX =
                        latticeNoise(x, 1, z, seed_ ^ 0x1234567u);
                    const float jitterZ =
                        latticeNoise(x, 1, z, seed_ ^ 0x7654321u);
                    const float treeHeight =
                        latticeNoise(x, 2, z, seed_ ^ 0xa341316cu);
                    const float canopySize =
                        latticeNoise(x, 3, z, seed_ ^ 0xa341316cu);
                    trees_.push_back({
                        x + jitterX * 2.0f - 1.0f,
                        z + jitterZ * 2.0f - 1.0f,
                        3.2f + treeHeight * 2.0f,
                        1.2f + canopySize * 0.7f});
                }
            }
        }
    }

    float meshVertexHeight(int localVertexX, int localVertexZ) const {
        return heightAt(std::clamp(localVertexX, 0, width_ - 1),
                        std::clamp(localVertexZ, 0, depth_ - 1));
    }

    void renderSurfaceTriangle(const Vec3& first, const Vec3& second,
                               const Vec3& third) const {
        const Vec3 edge1{second.x - first.x, second.y - first.y,
                         second.z - first.z};
        const Vec3 edge2{third.x - first.x, third.y - first.y,
                         third.z - first.z};
        Vec3 normal{edge1.y * edge2.z - edge1.z * edge2.y,
                    edge1.z * edge2.x - edge1.x * edge2.z,
                    edge1.x * edge2.y - edge1.y * edge2.x};
        const float length =
            std::sqrt(normal.x * normal.x + normal.y * normal.y +
                      normal.z * normal.z);
        if (length > 0.0f) {
            normal.x /= length;
            normal.y /= length;
            normal.z /= length;
        }
        if (normal.y < 0.0f) {
            normal = {-normal.x, -normal.y, -normal.z};
            glNormal3f(normal.x, normal.y, normal.z);
            glVertex3f(first.x, first.y, first.z);
            glVertex3f(third.x, third.y, third.z);
            glVertex3f(second.x, second.y, second.z);
            return;
        }
        glNormal3f(normal.x, normal.y, normal.z);
        glVertex3f(first.x, first.y, first.z);
        glVertex3f(second.x, second.y, second.z);
        glVertex3f(third.x, third.y, third.z);
    }

    void renderChunk(int chunkX, int chunkZ) const {
        const int minX = chunkX * kChunkSize;
        const int minZ = chunkZ * kChunkSize;
        const int maxX = std::min(minX + kChunkSize, width_);
        const int maxZ = std::min(minZ + kChunkSize, depth_);
        glBegin(GL_TRIANGLES);
        for (int z = minZ; z < maxZ; ++z) {
            for (int x = minX; x < maxX; ++x) {
                const float x0 = static_cast<float>(originX_ + x);
                const float z0 = static_cast<float>(originZ_ + z);
                const float x1 = x0 + 1.0f;
                const float z1 = z0 + 1.0f;
                const Vec3 p00{x0, meshVertexHeight(x, z), z0};
                const Vec3 p10{x1, meshVertexHeight(x + 1, z), z0};
                const Vec3 p01{x0, meshVertexHeight(x, z + 1), z1};
                const Vec3 p11{x1, meshVertexHeight(x + 1, z + 1), z1};
                const float surfaceHeight =
                    (p00.y + p10.y + p01.y + p11.y) * 0.25f;
                if (surfaceHeight >= 34.0f) {
                    glColor3f(0.83f, 0.84f, 0.81f);
                } else if (surfaceHeight >= 25.0f) {
                    glColor3f(0.47f, 0.45f, 0.40f);
                } else {
                    const float depthLight = std::max(
                        0.18f, std::exp(-(kWaterLevel - surfaceHeight) * 0.12f));
                    glColor3f(0.30f * depthLight, 0.58f * depthLight,
                              0.26f * depthLight);
                }
                if ((x + z) % 2 == 0) {
                    renderSurfaceTriangle(p00, p10, p11);
                    renderSurfaceTriangle(p00, p11, p01);
                } else {
                    renderSurfaceTriangle(p00, p10, p01);
                    renderSurfaceTriangle(p10, p11, p01);
                }

                const int top = static_cast<int>(heightAt(x, z));
                for (int y = 0; y < top; ++y) {
                    if (!solidAt(originX_ + x, y, originZ_ + z)) {
                        continue;
                    }
                    const float depthLight =
                        y < kWaterLevel
                            ? std::max(0.16f,
                                       std::exp(-(kWaterLevel - y) * 0.12f))
                            : 1.0f;
                    if (caveAirAt(originX_ + x - 1, y, originZ_ + z)) {
                        renderFace(originX_ + x, y, originZ_ + z, 0, false,
                                   depthLight);
                    }
                    if (caveAirAt(originX_ + x + 1, y, originZ_ + z)) {
                        renderFace(originX_ + x, y, originZ_ + z, 1, false,
                                   depthLight);
                    }
                    if (caveAirAt(originX_ + x, y - 1, originZ_ + z)) {
                        renderFace(originX_ + x, y, originZ_ + z, 2, false,
                                   depthLight);
                    }
                    if (caveAirAt(originX_ + x, y + 1, originZ_ + z)) {
                        renderFace(originX_ + x, y, originZ_ + z, 3, false,
                                   depthLight);
                    }
                    if (caveAirAt(originX_ + x, y, originZ_ + z - 1)) {
                        renderFace(originX_ + x, y, originZ_ + z, 4, false,
                                   depthLight);
                    }
                    if (caveAirAt(originX_ + x, y, originZ_ + z + 1)) {
                        renderFace(originX_ + x, y, originZ_ + z, 5, false,
                                   depthLight);
                    }
                }
            }
        }
        glEnd();
    }

    void invalidateChunks(int minX, int minZ, int maxX, int maxZ) {
        const int firstChunkX = minX / kChunkSize;
        const int lastChunkX = maxX / kChunkSize;
        const int firstChunkZ = minZ / kChunkSize;
        const int lastChunkZ = maxZ / kChunkSize;
        for (int chunkZ = firstChunkZ; chunkZ <= lastChunkZ; ++chunkZ) {
            for (int chunkX = firstChunkX; chunkX <= lastChunkX; ++chunkX) {
                GLuint& list = chunkLists_[chunkIndex(chunkX, chunkZ, chunksX())];
                if (list != 0) {
                    glDeleteLists(list, 1);
                    list = 0;
                }
            }
        }
    }

    void invalidateChunkRow(int chunkZ) {
        for (int chunkX = 0; chunkX < chunksX(); ++chunkX) {
            deleteChunkList(chunkX, chunkZ);
        }
    }

    void invalidateChunkColumn(int chunkX) {
        for (int chunkZ = 0; chunkZ < chunksZ(); ++chunkZ) {
            deleteChunkList(chunkX, chunkZ);
        }
    }

    void deleteChunkList(int chunkX, int chunkZ) {
        GLuint& list = chunkLists_[chunkIndex(chunkX, chunkZ, chunksX())];
        if (list != 0) {
            glDeleteLists(list, 1);
            list = 0;
        }
    }

    void renderFace(int x, int y, int z, int face, bool top,
                    float depthLight) const {
        const float left = static_cast<float>(x);
        const float right = left + 1.0f;
        const float bottom = static_cast<float>(y);
        const float ceiling = bottom + 1.0f;
        const float front = static_cast<float>(z);
        const float back = front + 1.0f;
        Vec3 normal{};
        std::array<Vec3, 4> corners{};
        switch (face) {
            case 0:
                normal = {-1.0f, 0.0f, 0.0f};
                corners = {{{left, bottom, front}, {left, bottom, back},
                            {left, ceiling, back}, {left, ceiling, front}}};
                break;
            case 1:
                normal = {1.0f, 0.0f, 0.0f};
                corners = {{{right, bottom, back}, {right, bottom, front},
                            {right, ceiling, front}, {right, ceiling, back}}};
                break;
            case 2:
                normal = {0.0f, -1.0f, 0.0f};
                corners = {{{left, bottom, back}, {right, bottom, back},
                            {right, bottom, front}, {left, bottom, front}}};
                break;
            case 3:
                normal = {0.0f, 1.0f, 0.0f};
                corners = {{{left, ceiling, front}, {right, ceiling, front},
                            {right, ceiling, back}, {left, ceiling, back}}};
                break;
            case 4:
                normal = {0.0f, 0.0f, -1.0f};
                corners = {{{right, bottom, front}, {left, bottom, front},
                            {left, ceiling, front}, {right, ceiling, front}}};
                break;
            default:
                normal = {0.0f, 0.0f, 1.0f};
                corners = {{{left, bottom, back}, {right, bottom, back},
                            {right, ceiling, back}, {left, ceiling, back}}};
                break;
        }

        float red = 0.36f;
        float green = 0.35f;
        float blue = 0.33f;
        if (top) {
            if (y >= 34) {
                red = 0.83f;
                green = 0.84f;
                blue = 0.81f;
            } else if (y >= 25) {
                red = 0.47f;
                green = 0.45f;
                blue = 0.40f;
            } else {
                red = 0.30f;
                green = 0.58f;
                blue = 0.26f;
            }
        } else if (y >= 26) {
            red = 0.43f;
            green = 0.42f;
            blue = 0.39f;
        } else if (y < kWaterLevel) {
            red = 0.39f;
            green = 0.31f;
            blue = 0.21f;
        }
        glColor3f(red * depthLight, green * depthLight, blue * depthLight);
        glNormal3f(normal.x, normal.y, normal.z);
        constexpr std::array<std::array<int, 6>, 6> triangles{{
            {{0, 1, 2, 0, 2, 3}}, {{0, 1, 2, 0, 2, 3}},
            {{0, 2, 1, 0, 3, 2}}, {{0, 1, 2, 0, 2, 3}},
            {{0, 1, 2, 0, 2, 3}}, {{0, 1, 2, 0, 2, 3}},
        }};
        for (int vertex : triangles[static_cast<std::size_t>(face)]) {
            const Vec3& corner = corners[static_cast<std::size_t>(vertex)];
            glVertex3f(corner.x, corner.y, corner.z);
        }
    }

    float sampleNoise(int x, int z, std::size_t layer) const {
        const std::array<int, 6> scales{64, 32, 16, 8, 4, 2};
        const int scale = scales[layer];
        const float gridX = static_cast<float>(x) / scale;
        const float gridZ = static_cast<float>(z) / scale;
        const int x0 = static_cast<int>(std::floor(gridX));
        const int z0 = static_cast<int>(std::floor(gridZ));
        const float tx = smoothStep(gridX - static_cast<float>(x0));
        const float tz = smoothStep(gridZ - static_cast<float>(z0));
        const std::uint32_t layerSeed =
            seed_ ^ (static_cast<std::uint32_t>(layer) * 0x9e3779b9u);
        const auto at = [layerSeed](int gx, int gz) {
            return latticeNoise(gx, 0, gz, layerSeed);
        };
        const float nearRow = mix(at(x0, z0), at(x0 + 1, z0), tx);
        const float farRow = mix(at(x0, z0 + 1), at(x0 + 1, z0 + 1), tx);
        return mix(nearRow, farRow, tz);
    }

    static float mix(float a, float b, float t) {
        return a + (b - a) * t;
    }
};

struct Player {
    float x = kWorldSize / 2.0f;
    float z = kWorldSize / 2.0f;
    float y = 0.0f;
    float verticalVelocity = 0.0f;
    float yaw = 0.0f;
    float cameraPitch = 0.30f;
    float roll = 0.0f;
    bool grounded = false;
    bool moving = false;
    float airSeconds = kMaxAirSeconds;
    float health = kMaxHealth;
    float drowningSeconds = 0.0f;
};

enum class MenuState {
    Main,
    Playing,
    Paused,
    Settings,
};

enum class GraphicsQuality {
    Low,
    Medium,
    High,
};

enum class MenuAction {
    Start,
    Resume,
    OpenSettings,
    Back,
    ToggleFullscreen,
    CycleQuality,
    ReturnToMain,
    Quit,
};

struct MenuButton {
    MenuAction action;
    std::string label;
    float x;
    float y;
    float width;
    float height;
};

float renderDistance(GraphicsQuality quality) {
    switch (quality) {
        case GraphicsQuality::Low:
            return 42.0f;
        case GraphicsQuality::Medium:
            return 72.0f;
        case GraphicsQuality::High:
            return 112.0f;
    }
    return 72.0f;
}

const char* qualityName(GraphicsQuality quality) {
    switch (quality) {
        case GraphicsQuality::Low:
            return "LOW";
        case GraphicsQuality::Medium:
            return "MEDIUM";
        case GraphicsQuality::High:
            return "HIGH";
    }
    return "MEDIUM";
}

bool isHeadUnderwater(const Player& player) {
    return player.y + 1.77f < kWaterLevel;
}

bool isBodyUnderwater(const Player& player) {
    return player.y + 0.75f < kWaterLevel;
}

void drawCube(float x, float y, float z, float width, float height, float depth,
              float red, float green, float blue) {
    const float left = x - width * 0.5f;
    const float right = x + width * 0.5f;
    const float bottom = y - height * 0.5f;
    const float top = y + height * 0.5f;
    const float front = z + depth * 0.5f;
    const float back = z - depth * 0.5f;

    glColor3f(red, green, blue);
    glBegin(GL_QUADS);
    glNormal3f(0.0f, 0.0f, 1.0f);
    glVertex3f(left, bottom, front);
    glVertex3f(right, bottom, front);
    glVertex3f(right, top, front);
    glVertex3f(left, top, front);

    glNormal3f(0.0f, 0.0f, -1.0f);
    glVertex3f(right, bottom, back);
    glVertex3f(left, bottom, back);
    glVertex3f(left, top, back);
    glVertex3f(right, top, back);

    glNormal3f(0.0f, 1.0f, 0.0f);
    glVertex3f(left, top, front);
    glVertex3f(right, top, front);
    glVertex3f(right, top, back);
    glVertex3f(left, top, back);

    glNormal3f(0.0f, -1.0f, 0.0f);
    glVertex3f(left, bottom, back);
    glVertex3f(right, bottom, back);
    glVertex3f(right, bottom, front);
    glVertex3f(left, bottom, front);

    glNormal3f(1.0f, 0.0f, 0.0f);
    glVertex3f(right, bottom, front);
    glVertex3f(right, bottom, back);
    glVertex3f(right, top, back);
    glVertex3f(right, top, front);

    glNormal3f(-1.0f, 0.0f, 0.0f);
    glVertex3f(left, bottom, back);
    glVertex3f(left, bottom, front);
    glVertex3f(left, top, front);
    glVertex3f(left, top, back);
    glEnd();
}

void renderTrees(const World& world, float centerX, float centerZ,
                float distance, float daylight) {
    for (const Tree& tree : world.trees()) {
        const float dx = tree.x - centerX;
        const float dz = tree.z - centerZ;
        if (dx * dx + dz * dz > distance * distance) {
            continue;
        }

        const float ground = world.surfaceHeight(tree.x, tree.z);
        const float canopyY = ground + tree.height;
        const float leafGreen = 0.28f + daylight * 0.17f;
        drawCube(tree.x, ground + tree.height * 0.40f, tree.z,
                 0.34f, tree.height * 0.82f, 0.34f,
                 0.40f, 0.25f, 0.12f);
        drawCube(tree.x, canopyY, tree.z,
                 tree.canopySize * 1.7f, tree.canopySize, tree.canopySize * 1.7f,
                 0.12f, leafGreen, 0.16f);
        drawCube(tree.x, canopyY + tree.canopySize * 0.55f, tree.z,
                 tree.canopySize * 1.2f, tree.canopySize * 0.75f,
                 tree.canopySize * 1.2f,
                 0.16f, leafGreen + 0.06f, 0.19f);
        drawCube(tree.x, canopyY - tree.canopySize * 0.55f, tree.z,
                 tree.canopySize * 2.0f, tree.canopySize * 0.65f,
                 tree.canopySize * 2.0f,
                 0.10f, leafGreen - 0.04f, 0.12f);
    }
}

void drawPlayer(const Player& player, double elapsedSeconds) {
    const float stride =
        player.moving ? static_cast<float>(std::sin(elapsedSeconds * 9.0) * 25.0) : 0.0f;

    glPushMatrix();
    glTranslatef(player.x, player.y, player.z);
    glRotatef(player.yaw * 180.0f / kPi, 0.0f, 1.0f, 0.0f);

    drawCube(0.0f, 1.02f, 0.0f, 0.64f, 0.68f, 0.38f,
             0.17f, 0.39f, 0.80f);
    drawCube(0.0f, 1.54f, 0.0f, 0.46f, 0.46f, 0.44f,
             0.91f, 0.72f, 0.54f);
    drawCube(-0.11f, 1.59f, 0.224f, 0.055f, 0.065f, 0.025f,
             0.10f, 0.12f, 0.16f);
    drawCube(0.11f, 1.59f, 0.224f, 0.055f, 0.065f, 0.025f,
             0.10f, 0.12f, 0.16f);

    glPushMatrix();
    glTranslatef(-0.40f, 1.25f, 0.0f);
    glRotatef(stride * 0.45f, 1.0f, 0.0f, 0.0f);
    drawCube(0.0f, -0.24f, 0.0f, 0.22f, 0.64f, 0.25f,
             0.91f, 0.72f, 0.54f);
    glPopMatrix();

    glPushMatrix();
    glTranslatef(0.40f, 1.25f, 0.0f);
    glRotatef(-stride * 0.45f, 1.0f, 0.0f, 0.0f);
    drawCube(0.0f, -0.24f, 0.0f, 0.22f, 0.64f, 0.25f,
             0.91f, 0.72f, 0.54f);
    glPopMatrix();

    glPushMatrix();
    glTranslatef(-0.17f, 0.65f, 0.0f);
    glRotatef(stride, 1.0f, 0.0f, 0.0f);
    drawCube(0.0f, -0.34f, 0.0f, 0.27f, 0.68f, 0.30f,
             0.23f, 0.27f, 0.34f);
    glPopMatrix();

    glPushMatrix();
    glTranslatef(0.17f, 0.65f, 0.0f);
    glRotatef(-stride, 1.0f, 0.0f, 0.0f);
    drawCube(0.0f, -0.34f, 0.0f, 0.27f, 0.68f, 0.30f,
             0.23f, 0.27f, 0.34f);
    glPopMatrix();

    glPopMatrix();
}

void renderWater(const World& world) {
    const float worldStartX = static_cast<float>(world.originX());
    const float worldStartZ = static_cast<float>(world.originZ());
    const float worldEndX = static_cast<float>(world.maxX());
    const float worldEndZ = static_cast<float>(world.maxZ());
    glDisable(GL_LIGHTING);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glDepthMask(GL_FALSE);
    glColor4f(0.18f, 0.48f, 0.72f, 0.60f);

    glBegin(GL_TRIANGLES);
    glNormal3f(0.0f, 1.0f, 0.0f);
    glVertex3f(worldStartX, kWaterLevel, worldStartZ);
    glVertex3f(worldEndX, kWaterLevel, worldEndZ);
    glVertex3f(worldEndX, kWaterLevel, worldStartZ);
    glVertex3f(worldStartX, kWaterLevel, worldStartZ);
    glVertex3f(worldStartX, kWaterLevel, worldEndZ);
    glVertex3f(worldEndX, kWaterLevel, worldEndZ);
    glEnd();

    glDepthMask(GL_TRUE);
    glDisable(GL_BLEND);
    glEnable(GL_LIGHTING);
}

void drawAirMeter(int width, int height, float airSeconds) {
    if (width <= 0 || height <= 0) {
        return;
    }

    const float meterWidth = std::min(240.0f, static_cast<float>(width) * 0.6f);
    const float meterHeight = 18.0f;
    const float left = (static_cast<float>(width) - meterWidth) * 0.5f;
    const float top = static_cast<float>(height) - 38.0f;
    const float fraction = std::clamp(airSeconds / kMaxAirSeconds, 0.0f, 1.0f);

    glMatrixMode(GL_PROJECTION);
    glPushMatrix();
    glLoadIdentity();
    glOrtho(0.0, width, height, 0.0, -1.0, 1.0);
    glMatrixMode(GL_MODELVIEW);
    glPushMatrix();
    glLoadIdentity();
    glDisable(GL_LIGHTING);
    glDisable(GL_DEPTH_TEST);

    glColor4f(0.02f, 0.08f, 0.13f, 0.85f);
    glBegin(GL_QUADS);
    glVertex2f(left - 5.0f, top - 5.0f);
    glVertex2f(left + meterWidth + 5.0f, top - 5.0f);
    glVertex2f(left + meterWidth + 5.0f, top + meterHeight + 5.0f);
    glVertex2f(left - 5.0f, top + meterHeight + 5.0f);
    glEnd();

    glColor3f(0.10f, 0.19f, 0.25f);
    glBegin(GL_QUADS);
    glVertex2f(left, top);
    glVertex2f(left + meterWidth, top);
    glVertex2f(left + meterWidth, top + meterHeight);
    glVertex2f(left, top + meterHeight);
    glEnd();

    glColor3f(0.20f, 0.77f, 0.94f);
    glBegin(GL_QUADS);
    glVertex2f(left, top);
    glVertex2f(left + meterWidth * fraction, top);
    glVertex2f(left + meterWidth * fraction, top + meterHeight);
    glVertex2f(left, top + meterHeight);
    glEnd();

    glEnable(GL_DEPTH_TEST);
    glEnable(GL_LIGHTING);
    glMatrixMode(GL_MODELVIEW);
    glPopMatrix();
    glMatrixMode(GL_PROJECTION);
    glPopMatrix();
    glMatrixMode(GL_MODELVIEW);
}

std::array<std::uint8_t, 7> glyphRows(char character) {
    switch (character) {
        case 'A': return {14, 17, 17, 31, 17, 17, 17};
        case 'B': return {30, 17, 17, 30, 17, 17, 30};
        case 'C': return {14, 17, 16, 16, 16, 17, 14};
        case 'D': return {30, 17, 17, 17, 17, 17, 30};
        case 'E': return {31, 16, 16, 30, 16, 16, 31};
        case 'F': return {31, 16, 16, 30, 16, 16, 16};
        case 'G': return {14, 17, 16, 23, 17, 17, 15};
        case 'H': return {17, 17, 17, 31, 17, 17, 17};
        case 'I': return {14, 4, 4, 4, 4, 4, 14};
        case 'J': return {7, 2, 2, 2, 18, 18, 12};
        case 'K': return {17, 18, 20, 24, 20, 18, 17};
        case 'L': return {16, 16, 16, 16, 16, 16, 31};
        case 'M': return {17, 27, 21, 21, 17, 17, 17};
        case 'N': return {17, 25, 25, 21, 19, 19, 17};
        case 'O': return {14, 17, 17, 17, 17, 17, 14};
        case 'P': return {30, 17, 17, 30, 16, 16, 16};
        case 'Q': return {14, 17, 17, 17, 21, 18, 13};
        case 'R': return {30, 17, 17, 30, 20, 18, 17};
        case 'S': return {15, 16, 16, 14, 1, 1, 30};
        case 'T': return {31, 4, 4, 4, 4, 4, 4};
        case 'U': return {17, 17, 17, 17, 17, 17, 14};
        case 'V': return {17, 17, 17, 17, 17, 10, 4};
        case 'W': return {17, 17, 17, 21, 21, 21, 10};
        case 'X': return {17, 17, 10, 4, 10, 17, 17};
        case 'Y': return {17, 17, 10, 4, 4, 4, 4};
        case 'Z': return {31, 1, 2, 4, 8, 16, 31};
        case '0': return {14, 17, 19, 21, 25, 17, 14};
        case '1': return {4, 12, 4, 4, 4, 4, 14};
        case '2': return {14, 17, 1, 2, 4, 8, 31};
        case '3': return {30, 1, 1, 14, 1, 1, 30};
        case '4': return {2, 6, 10, 18, 31, 2, 2};
        case '5': return {31, 16, 16, 30, 1, 1, 30};
        case '6': return {14, 16, 16, 30, 17, 17, 14};
        case '7': return {31, 1, 2, 4, 8, 8, 8};
        case '8': return {14, 17, 17, 14, 17, 17, 14};
        case '9': return {14, 17, 17, 15, 1, 1, 14};
        case ':': return {0, 4, 4, 0, 4, 4, 0};
        case '.': return {0, 0, 0, 0, 0, 12, 12};
        case '-': return {0, 0, 0, 31, 0, 0, 0};
        case '/': return {1, 2, 2, 4, 8, 8, 16};
        default: return {};
    }
}

void drawText(const std::string& text, float x, float y, float scale,
              float red, float green, float blue) {
    glColor3f(red, green, blue);
    glBegin(GL_QUADS);
    float cursor = x;
    for (char character : text) {
        const auto rows = glyphRows(character);
        for (int row = 0; row < 7; ++row) {
            for (int column = 0; column < 5; ++column) {
                if ((rows[static_cast<std::size_t>(row)] &
                     (1u << (4 - column))) == 0) {
                    continue;
                }
                const float left = cursor + static_cast<float>(column) * scale;
                const float top = y + static_cast<float>(row) * scale;
                glVertex2f(left, top);
                glVertex2f(left + scale, top);
                glVertex2f(left + scale, top + scale);
                glVertex2f(left, top + scale);
            }
        }
        cursor += scale * 6.0f;
    }
    glEnd();
}

void drawDebugOverlay(int width, int height, const Player& player,
                      const World& world, float fps, float frameMilliseconds,
                      float timeOfDay, float distance,
                      std::size_t generatedCaves, double generationMilliseconds) {
    if (width <= 0 || height <= 0) {
        return;
    }
    const auto format = [](float value, int precision = 1) {
        std::ostringstream stream;
        stream << std::fixed << std::setprecision(precision) << value;
        return stream.str();
    };
    const std::array<std::string, 9> lines{{
        "DEBUG INFO  ALT 1 TOGGLE ALT 2 REBUILD ALT 3 NEW WORLD",
        "FPS " + std::to_string(static_cast<int>(std::round(fps))) +
            " FRAME MS " + std::to_string(static_cast<int>(std::round(frameMilliseconds))),
        "PLAYER XYZ " + format(player.x) + " " + format(player.y) + " " +
            format(player.z),
        "CAMERA ROLL PITCH YAW " +
            format(player.roll) + " " +
            format(player.cameraPitch * 180.0f / kPi) + " " +
            format(player.yaw * 180.0f / kPi),
        "HEALTH " + format(player.health) + " AIR " + format(player.airSeconds) +
            " DROWN " + format(player.drowningSeconds),
        "WORLD SEED " + std::to_string(world.seed()) + " SIZE " +
            std::to_string(world.width()) + " X " +
            std::to_string(world.depth()) + " X 64",
        "SOLID VOXELS " + std::to_string(world.solidBlockCount()) +
            " CAVE VOXELS " + std::to_string(generatedCaves),
        "TREES " + std::to_string(world.trees().size()) +
            " REDRAWS " + std::to_string(world.redrawCount()) +
            " GEN MS " + format(static_cast<float>(generationMilliseconds)),
        "MEMORY MB " +
            format(static_cast<float>(world.memoryBytes()) / (1024.0f * 1024.0f)) +
            " DRAW DIST " + std::to_string(static_cast<int>(distance)) +
            " DAY SEC " + format(timeOfDay),
    }};

    glMatrixMode(GL_PROJECTION);
    glPushMatrix();
    glLoadIdentity();
    glOrtho(0.0, width, height, 0.0, -1.0, 1.0);
    glMatrixMode(GL_MODELVIEW);
    glPushMatrix();
    glLoadIdentity();
    glDisable(GL_FOG);
    glDisable(GL_LIGHTING);
    glDisable(GL_DEPTH_TEST);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glColor4f(0.01f, 0.025f, 0.04f, 0.82f);
    glBegin(GL_QUADS);
    glVertex2f(12.0f, 12.0f);
    glVertex2f(std::min(static_cast<float>(width) - 12.0f, 700.0f), 12.0f);
    glVertex2f(std::min(static_cast<float>(width) - 12.0f, 700.0f), 190.0f);
    glVertex2f(12.0f, 190.0f);
    glEnd();
    const float scale = std::clamp(static_cast<float>(width) / 1000.0f * 2.0f,
                                   1.4f, 2.0f);
    for (std::size_t i = 0; i < lines.size(); ++i) {
        drawText(lines[i], 22.0f, 20.0f + static_cast<float>(i) * 18.0f,
                 scale, 0.72f, 0.93f, 1.0f);
    }
    glDisable(GL_BLEND);
    glEnable(GL_DEPTH_TEST);
    glEnable(GL_LIGHTING);
    glEnable(GL_FOG);
    glMatrixMode(GL_MODELVIEW);
    glPopMatrix();
    glMatrixMode(GL_PROJECTION);
    glPopMatrix();
    glMatrixMode(GL_MODELVIEW);
}

std::vector<MenuButton> menuButtons(MenuState state, GraphicsQuality quality,
                                    bool fullscreen, int width, int height) {
    const float buttonWidth = std::min(360.0f, static_cast<float>(width) * 0.82f);
    const float buttonHeight = 48.0f;
    const float gap = 12.0f;
    const float left = (static_cast<float>(width) - buttonWidth) * 0.5f;
    const float centerY = static_cast<float>(height) * 0.52f;
    std::vector<std::pair<MenuAction, std::string>> entries;

    if (state == MenuState::Main) {
        entries = {{MenuAction::Start, "PLAY"},
                   {MenuAction::OpenSettings, "SETTINGS"},
                   {MenuAction::Quit, "QUIT"}};
    } else if (state == MenuState::Paused) {
        entries = {{MenuAction::Resume, "RESUME"},
                   {MenuAction::OpenSettings, "SETTINGS"},
                   {MenuAction::ReturnToMain, "MAIN MENU"},
                   {MenuAction::Quit, "QUIT"}};
    } else if (state == MenuState::Settings) {
        entries = {
            {MenuAction::CycleQuality,
             std::string("RENDER DISTANCE: ") + qualityName(quality)},
            {MenuAction::ToggleFullscreen,
             fullscreen ? "FULLSCREEN: ON" : "FULLSCREEN: OFF"},
            {MenuAction::Back, "BACK"},
        };
    }

    if (entries.empty()) {
        return {};
    }

    std::vector<MenuButton> buttons;
    buttons.reserve(entries.size());
    const float totalHeight =
        static_cast<float>(entries.size()) * buttonHeight +
        static_cast<float>(entries.size() - 1) * gap;
    const float top = centerY - totalHeight * 0.5f + 18.0f;
    for (std::size_t i = 0; i < entries.size(); ++i) {
        buttons.push_back({entries[i].first, entries[i].second, left,
                           top + static_cast<float>(i) * (buttonHeight + gap),
                           buttonWidth, buttonHeight});
    }
    return buttons;
}

void drawMenuOverlay(MenuState state, const std::vector<MenuButton>& buttons,
                     std::size_t selected, int width, int height) {
    if (state == MenuState::Playing || width <= 0 || height <= 0) {
        return;
    }

    glMatrixMode(GL_PROJECTION);
    glPushMatrix();
    glLoadIdentity();
    glOrtho(0.0, width, height, 0.0, -1.0, 1.0);
    glMatrixMode(GL_MODELVIEW);
    glPushMatrix();
    glLoadIdentity();
    glDisable(GL_FOG);
    glDisable(GL_LIGHTING);
    glDisable(GL_DEPTH_TEST);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);

    glColor4f(0.015f, 0.035f, 0.065f,
              state == MenuState::Main ? 0.72f : 0.78f);
    glBegin(GL_QUADS);
    glVertex2f(0.0f, 0.0f);
    glVertex2f(static_cast<float>(width), 0.0f);
    glVertex2f(static_cast<float>(width), static_cast<float>(height));
    glVertex2f(0.0f, static_cast<float>(height));
    glEnd();

    const float titleScale = std::min(6.0f, static_cast<float>(width) / 75.0f);
    const std::string title = state == MenuState::Main
                                  ? "VOXEL HEIGHTS"
                                  : state == MenuState::Paused ? "PAUSED" : "SETTINGS";
    const float titleWidth = static_cast<float>(title.size()) * titleScale * 6.0f;
    drawText(title, (static_cast<float>(width) - titleWidth) * 0.5f,
             static_cast<float>(height) * 0.21f, titleScale,
             0.91f, 0.96f, 1.0f);

    const float preferredTextScale =
        std::clamp(static_cast<float>(width) / 250.0f, 2.0f, 3.2f);
    for (std::size_t i = 0; i < buttons.size(); ++i) {
        const MenuButton& button = buttons[i];
        const bool isSelected = i == selected;
        const float textScale = std::min(
            preferredTextScale,
            (button.width - 24.0f) /
                (static_cast<float>(button.label.size()) * 6.0f));
        glColor4f(isSelected ? 0.16f : 0.07f,
                  isSelected ? 0.40f : 0.14f,
                  isSelected ? 0.54f : 0.20f, 0.94f);
        glBegin(GL_QUADS);
        glVertex2f(button.x, button.y);
        glVertex2f(button.x + button.width, button.y);
        glVertex2f(button.x + button.width, button.y + button.height);
        glVertex2f(button.x, button.y + button.height);
        glEnd();

        const float labelWidth =
            static_cast<float>(button.label.size()) * textScale * 6.0f;
        drawText(button.label,
                 button.x + (button.width - labelWidth) * 0.5f,
                 button.y + (button.height - textScale * 7.0f) * 0.5f,
                 textScale, 0.94f, 0.97f, 1.0f);
    }

    if (state == MenuState::Settings) {
        const std::string footer =
            "UP DOWN ENTER SELECT LEFT RIGHT CHANGE ESC BACK";
        const float footerScale = std::min(
            2.0f, (static_cast<float>(width) - 36.0f) /
                      (static_cast<float>(footer.size()) * 6.0f));
        drawText(footer, 18.0f, static_cast<float>(height) - 36.0f, footerScale,
                 0.72f, 0.81f, 0.90f);
    } else {
        const std::string footer = "WASD MOVE SPACE JUMP MOUSE LOOK ESC PAUSE";
        const float footerScale = std::min(
            2.0f, (static_cast<float>(width) - 36.0f) /
                      (static_cast<float>(footer.size()) * 6.0f));
        drawText(footer, 18.0f, static_cast<float>(height) - 36.0f, footerScale,
                 0.72f, 0.81f, 0.90f);
    }

    glDisable(GL_BLEND);
    glEnable(GL_DEPTH_TEST);
    glEnable(GL_LIGHTING);
    glEnable(GL_FOG);
    glMatrixMode(GL_MODELVIEW);
    glPopMatrix();
    glMatrixMode(GL_PROJECTION);
    glPopMatrix();
    glMatrixMode(GL_MODELVIEW);
}

void drawUnderwaterTint(int width, int height) {
    if (width <= 0 || height <= 0) {
        return;
    }
    glMatrixMode(GL_PROJECTION);
    glPushMatrix();
    glLoadIdentity();
    glOrtho(0.0, width, height, 0.0, -1.0, 1.0);
    glMatrixMode(GL_MODELVIEW);
    glPushMatrix();
    glLoadIdentity();
    glDisable(GL_FOG);
    glDisable(GL_LIGHTING);
    glDisable(GL_DEPTH_TEST);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glColor4f(0.015f, 0.18f, 0.33f, 0.22f);
    glBegin(GL_QUADS);
    glVertex2f(0.0f, 0.0f);
    glVertex2f(static_cast<float>(width), 0.0f);
    glVertex2f(static_cast<float>(width), static_cast<float>(height));
    glVertex2f(0.0f, static_cast<float>(height));
    glEnd();
    glDisable(GL_BLEND);
    glEnable(GL_DEPTH_TEST);
    glEnable(GL_LIGHTING);
    glEnable(GL_FOG);
    glMatrixMode(GL_MODELVIEW);
    glPopMatrix();
    glMatrixMode(GL_PROJECTION);
    glPopMatrix();
    glMatrixMode(GL_MODELVIEW);
}

Vec3 cameraPosition(const Player& player, const World& world) {
    const float targetX = player.x;
    const float targetY = player.y + 1.0f;
    const float targetZ = player.z;
    const float horizontalDistance = 6.0f * std::cos(player.cameraPitch);
    Vec3 eye{
        targetX - std::sin(player.yaw) * horizontalDistance,
        targetY + 6.0f * std::sin(player.cameraPitch),
        targetZ - std::cos(player.yaw) * horizontalDistance,
    };
    const Vec3 target{targetX, targetY, targetZ};
    Vec3 lastSafePosition = target;
    const bool playerAboveSurface =
        player.y >= world.surfaceHeight(player.x, player.z) - 0.5f;
    const auto cameraBlocked = [&](const Vec3& position) {
        if (playerAboveSurface) {
            return position.y - 0.45f <
                   world.surfaceHeight(position.x, position.z);
        }
        return world.solidAt(static_cast<int>(std::floor(position.x)),
                             static_cast<int>(std::floor(position.y - 0.45f)),
                             static_cast<int>(std::floor(position.z)));
    };

    for (int step = 1; step <= 40; ++step) {
        const float fraction = static_cast<float>(step) / 40.0f;
        const Vec3 sample{
            target.x + (eye.x - target.x) * fraction,
            target.y + (eye.y - target.y) * fraction,
            target.z + (eye.z - target.z) * fraction,
        };
        if (cameraBlocked(sample)) {
            const float safeDistanceX = lastSafePosition.x - target.x;
            const float safeDistanceY = lastSafePosition.y - target.y;
            const float safeDistanceZ = lastSafePosition.z - target.z;
            const float safeDistanceSquared =
                safeDistanceX * safeDistanceX + safeDistanceY * safeDistanceY +
                safeDistanceZ * safeDistanceZ;
            if (safeDistanceSquared < 0.75f * 0.75f) {
                Vec3 fallback{
                    target.x + (eye.x - target.x) * 0.5f,
                    target.y + 2.5f,
                    target.z + (eye.z - target.z) * 0.5f,
                };
                for (int lift = 0; lift < 24; ++lift) {
                    if (!cameraBlocked(fallback)) {
                        return fallback;
                    }
                    fallback.y += 0.25f;
                }
                return fallback;
            }
            return lastSafePosition;
        }
        lastSafePosition = sample;
    }
    return eye;
}

float daylightAt(float timeOfDay) {
    const float phase = timeOfDay * (2.0f * kPi / kDayLengthSeconds);
    return std::clamp(0.16f + 0.84f * std::max(0.0f, std::sin(phase)), 0.16f, 1.0f);
}

void configureCamera(const Player& player, const World& world,
                    const Viewport& viewport, float timeOfDay,
                    float distance, bool underwater) {
    const float aspect = static_cast<float>(viewport.width) /
                         static_cast<float>(std::max(viewport.height, 1));
    const float targetX = player.x;
    const float targetY = player.y + 1.0f;
    const float targetZ = player.z;
    const Vec3 eye = cameraPosition(player, world);
    const float daylight = daylightAt(timeOfDay);

    glViewport(viewport.x, viewport.y, viewport.width, viewport.height);
    glMatrixMode(GL_PROJECTION);
    glLoadIdentity();
    gluPerspective(68.0, aspect, 0.1, 160.0);

    glMatrixMode(GL_MODELVIEW);
    glLoadIdentity();
    gluLookAt(eye.x, eye.y, eye.z, targetX, targetY, targetZ,
              0.0, 1.0, 0.0);

    const float phase = timeOfDay * (2.0f * kPi / kDayLengthSeconds);
    const std::array<GLfloat, 4> lightPosition{
        std::cos(phase), std::max(0.12f, std::sin(phase)), 0.35f, 0.0f};
    glLightfv(GL_LIGHT0, GL_POSITION, lightPosition.data());
    const GLfloat ambientLevel = 0.16f + daylight * 0.32f;
    const GLfloat diffuseLevel = 0.25f + daylight * 0.72f;
    const std::array<GLfloat, 4> ambient{
        ambientLevel, ambientLevel * 0.98f, ambientLevel * 0.90f, 1.0f};
    const std::array<GLfloat, 4> diffuse{
        diffuseLevel, diffuseLevel * 0.95f, diffuseLevel * 0.86f, 1.0f};
    glLightfv(GL_LIGHT0, GL_AMBIENT, ambient.data());
    glLightfv(GL_LIGHT0, GL_DIFFUSE, diffuse.data());

    const std::array<GLfloat, 4> sky{
        underwater ? 0.025f : 0.11f + daylight * 0.45f,
        underwater ? 0.15f : 0.13f + daylight * 0.60f,
        underwater ? 0.26f : 0.23f + daylight * 0.65f,
        1.0f};
    glClearColor(sky[0], sky[1], sky[2], sky[3]);

    glEnable(GL_FOG);
    const std::array<GLfloat, 4> fogColor{
        underwater ? 0.035f : sky[0],
        underwater ? 0.19f : sky[1],
        underwater ? 0.31f : sky[2],
        1.0f};
    glFogi(GL_FOG_MODE, underwater ? GL_EXP : GL_LINEAR);
    glFogfv(GL_FOG_COLOR, fogColor.data());
    if (underwater) {
        glFogf(GL_FOG_DENSITY, 0.065f);
    } else {
        glFogf(GL_FOG_START, distance * 0.45f);
        glFogf(GL_FOG_END, distance);
    }
}

void updatePlayer(Player& player, const World& world, const Uint8* keys,
                  float deltaSeconds) {
    float forwardInput = static_cast<float>(keys[SDL_SCANCODE_W]) -
                         static_cast<float>(keys[SDL_SCANCODE_S]);
    float strafeInput = static_cast<float>(keys[SDL_SCANCODE_D]) -
                        static_cast<float>(keys[SDL_SCANCODE_A]);
    const float inputLength = std::sqrt(forwardInput * forwardInput +
                                        strafeInput * strafeInput);
    player.moving = inputLength > 0.0f;
    if (player.moving) {
        forwardInput /= inputLength;
        strafeInput /= inputLength;
        const float speed = (isBodyUnderwater(player) ? 3.2f : 6.0f) * deltaSeconds;
        const float moveX = (std::sin(player.yaw) * forwardInput -
                             std::cos(player.yaw) * strafeInput) * speed;
        const float moveZ = (std::cos(player.yaw) * forwardInput +
                             std::sin(player.yaw) * strafeInput) * speed;
        const auto canMoveTo = [&player, &world](float x, float z) {
            if (world.treeCollision(x, z, 0.34f)) {
                return false;
            }
            if (!world.collidesWithPlayer(x, player.y, z)) {
                return true;
            }
            if (!player.grounded || isBodyUnderwater(player)) {
                return false;
            }
            const float stepHeight =
                world.groundBelow(x, z, player.y + 1.05f);
            if (stepHeight <= player.y || stepHeight > player.y + 1.05f ||
                world.collidesWithPlayer(x, stepHeight, z)) {
                return false;
            }
            player.y = stepHeight;
            return true;
        };
        if (canMoveTo(player.x + moveX, player.z + moveZ)) {
            player.x += moveX;
            player.z += moveZ;
        } else {
            if (canMoveTo(player.x + moveX, player.z)) {
                player.x += moveX;
            }
            if (canMoveTo(player.x, player.z + moveZ)) {
                player.z += moveZ;
            }
        }
    }

    player.x = std::clamp(player.x, static_cast<float>(world.originX() + 1),
                          static_cast<float>(world.maxX() - 2));
    player.z = std::clamp(player.z, static_cast<float>(world.originZ() + 1),
                          static_cast<float>(world.maxZ() - 2));

    if (isBodyUnderwater(player)) {
        const float swimInput =
            static_cast<float>(keys[SDL_SCANCODE_SPACE]) -
            static_cast<float>(keys[SDL_SCANCODE_LCTRL]) -
            static_cast<float>(keys[SDL_SCANCODE_RCTRL]);
        const float buoyancy = player.airSeconds > 0.0f ? 1.2f : -2.0f;
        player.verticalVelocity += (swimInput * 16.0f + buoyancy) * deltaSeconds;
        player.verticalVelocity *= std::max(0.0f, 1.0f - 1.1f * deltaSeconds);
        player.verticalVelocity =
            std::clamp(player.verticalVelocity, -5.0f, 5.0f);
    } else {
        player.verticalVelocity -= 20.0f * deltaSeconds;
    }
    const float previousY = player.y;
    player.y += player.verticalVelocity * deltaSeconds;
    if (world.collidesWithPlayer(player.x, player.y, player.z)) {
        player.y = previousY;
        player.verticalVelocity = 0.0f;
    }
    const float groundHeight = world.groundBelow(player.x, player.z, player.y + 1.0f);
    if (player.y <= groundHeight) {
        player.y = groundHeight;
        player.verticalVelocity = 0.0f;
        player.grounded = true;
    } else {
        player.grounded = false;
    }

    if (isHeadUnderwater(player)) {
        player.airSeconds = std::max(0.0f, player.airSeconds - deltaSeconds);
    } else {
        player.airSeconds =
            std::min(kMaxAirSeconds, player.airSeconds + deltaSeconds * 3.0f);
    }

    if (player.airSeconds <= 0.0f && isHeadUnderwater(player)) {
        player.drowningSeconds += deltaSeconds;
        player.health = std::max(0.0f, player.health - 12.0f * deltaSeconds);
    } else {
        player.drowningSeconds = 0.0f;
    }

    if (player.health <= 0.0f) {
        float spawnX = player.x;
        float spawnZ = player.z;
        world.findSpawn(spawnX, spawnZ);
        player.x = spawnX;
        player.z = spawnZ;
        player.y = world.groundBelow(spawnX, spawnZ, static_cast<float>(kWorldHeight));
        player.verticalVelocity = 0.0f;
        player.airSeconds = kMaxAirSeconds;
        player.health = kMaxHealth;
        player.drowningSeconds = 0.0f;
        player.grounded = true;
    }
}

void configureLighting() {
    glEnable(GL_DEPTH_TEST);
    glEnable(GL_NORMALIZE);
    glEnable(GL_LIGHTING);
    glEnable(GL_LIGHT0);
    glEnable(GL_COLOR_MATERIAL);
    glColorMaterial(GL_FRONT_AND_BACK, GL_AMBIENT_AND_DIFFUSE);

    constexpr std::array<GLfloat, 4> ambient{0.42f, 0.42f, 0.42f, 1.0f};
    constexpr std::array<GLfloat, 4> diffuse{0.85f, 0.82f, 0.73f, 1.0f};
    glLightfv(GL_LIGHT0, GL_AMBIENT, ambient.data());
    glLightfv(GL_LIGHT0, GL_DIFFUSE, diffuse.data());

    glClearColor(0.58f, 0.77f, 0.93f, 1.0f);
}

}  // namespace

int main() {
    SDL_Window* window = nullptr;
    SDL_GLContext context = nullptr;

    try {
        if (SDL_Init(SDL_INIT_VIDEO) != 0) {
            throw std::runtime_error(std::string("SDL initialization failed: ") +
                                     SDL_GetError());
        }

        SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 2);
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 1);
        SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);
        SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 24);

        window = SDL_CreateWindow(
            "Voxel Heights | WASD move, Space jump/swim, Alt+1/2/3 debug/world, Esc pause",
            SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, 960, 720,
            SDL_WINDOW_OPENGL | SDL_WINDOW_RESIZABLE | SDL_WINDOW_ALLOW_HIGHDPI);
        if (window == nullptr) {
            throw std::runtime_error(std::string("Window creation failed: ") +
                                     SDL_GetError());
        }
        SDL_SetWindowMinimumSize(window, 640, 480);

        context = SDL_GL_CreateContext(window);
        if (context == nullptr) {
            throw std::runtime_error(std::string("OpenGL context creation failed: ") +
                                     SDL_GetError());
        }
        if (SDL_GL_SetSwapInterval(1) != 0) {
            std::cerr << "VSync unavailable; continuing without it: "
                      << SDL_GetError() << '\n';
        }
        std::random_device randomDevice;
        std::uint32_t worldSeed = static_cast<std::uint32_t>(randomDevice());
        auto generationStart = std::chrono::steady_clock::now();
        auto world = std::make_unique<World>(worldSeed);
        double generationMilliseconds =
            std::chrono::duration<double, std::milli>(
                std::chrono::steady_clock::now() - generationStart)
                .count();
        std::size_t generatedCaves = world->caveCellCount();
        Player player;
        world->findSpawn(player.x, player.z);
        player.y = world->groundBelow(player.x, player.z,
                                      static_cast<float>(kWorldHeight));
        configureLighting();

        MenuState menuState = MenuState::Main;
        MenuState settingsReturn = MenuState::Main;
        GraphicsQuality quality = GraphicsQuality::Medium;
        bool fullscreen = false;
        bool running = true;
        bool debugOverlay = false;
        std::size_t selectedButton = 0;
        float timeOfDay = kDayLengthSeconds * 0.25f;
        float smoothedFps = 0.0f;

        const auto setMouseCapture = [&](bool captured) {
            if (SDL_SetRelativeMouseMode(captured ? SDL_TRUE : SDL_FALSE) != 0) {
                throw std::runtime_error(std::string("Mouse capture change failed: ") +
                                         SDL_GetError());
            }
            SDL_SetWindowGrab(window, captured ? SDL_TRUE : SDL_FALSE);
        };

        const auto regenerateWorld = [&](std::uint32_t seed) {
            const auto start = std::chrono::steady_clock::now();
            worldSeed = seed;
            world = std::make_unique<World>(worldSeed);
            generationMilliseconds =
                std::chrono::duration<double, std::milli>(
                    std::chrono::steady_clock::now() - start)
                    .count();
            generatedCaves = world->caveCellCount();
            player = Player{};
            world->findSpawn(player.x, player.z);
            player.y = world->groundBelow(
                player.x, player.z, static_cast<float>(kWorldHeight));
        };

        const auto applyAction = [&](MenuAction action) {
            switch (action) {
                case MenuAction::Start:
                    player = Player{};
                    world->findSpawn(player.x, player.z);
                    player.y = world->groundBelow(
                        player.x, player.z, static_cast<float>(kWorldHeight));
                    timeOfDay = kDayLengthSeconds * 0.25f;
                    [[fallthrough]];
                case MenuAction::Resume:
                    setMouseCapture(true);
                    menuState = MenuState::Playing;
                    selectedButton = 0;
                    break;
                case MenuAction::OpenSettings:
                    settingsReturn = menuState;
                    menuState = MenuState::Settings;
                    selectedButton = 0;
                    break;
                case MenuAction::Back:
                    menuState = settingsReturn;
                    selectedButton = 0;
                    break;
                case MenuAction::ToggleFullscreen: {
                    const bool requestedFullscreen = !fullscreen;
                    const Uint32 flags = requestedFullscreen
                                             ? SDL_WINDOW_FULLSCREEN_DESKTOP
                                             : 0;
                    if (SDL_SetWindowFullscreen(window, flags) != 0) {
                        std::cerr << "Could not change fullscreen mode: "
                                  << SDL_GetError() << '\n';
                    } else {
                        fullscreen = requestedFullscreen;
                    }
                    break;
                }
                case MenuAction::CycleQuality:
                    switch (quality) {
                        case GraphicsQuality::Low:
                            quality = GraphicsQuality::Medium;
                            break;
                        case GraphicsQuality::Medium:
                            quality = GraphicsQuality::High;
                            break;
                        case GraphicsQuality::High:
                            quality = GraphicsQuality::Low;
                            break;
                    }
                    break;
                case MenuAction::ReturnToMain:
                    setMouseCapture(false);
                    menuState = MenuState::Main;
                    selectedButton = 0;
                    break;
                case MenuAction::Quit:
                    running = false;
                    break;
            }
        };

        Uint64 previousCounter = SDL_GetPerformanceCounter();
        while (running) {
            SDL_Event event;
            while (SDL_PollEvent(&event)) {
                if (event.type == SDL_QUIT) {
                    running = false;
                } else if (event.type == SDL_KEYDOWN && event.key.repeat == 0 &&
                           (event.key.keysym.mod & KMOD_ALT) != 0 &&
                           event.key.keysym.scancode == SDL_SCANCODE_1) {
                    debugOverlay = !debugOverlay;
                } else if (event.type == SDL_KEYDOWN && event.key.repeat == 0 &&
                           (event.key.keysym.mod & KMOD_ALT) != 0 &&
                           event.key.keysym.scancode == SDL_SCANCODE_2) {
                    world->redrawAround(player.x, player.z,
                                        renderDistance(quality));
                    generatedCaves = world->caveCellCount();
                } else if (event.type == SDL_KEYDOWN && event.key.repeat == 0 &&
                           (event.key.keysym.mod & KMOD_ALT) != 0 &&
                           event.key.keysym.scancode == SDL_SCANCODE_3) {
                    std::uint32_t newSeed =
                        static_cast<std::uint32_t>(randomDevice());
                    if (newSeed == worldSeed) {
                        ++newSeed;
                    }
                    regenerateWorld(newSeed);
                    timeOfDay = kDayLengthSeconds * 0.25f;
                } else if (event.type == SDL_WINDOWEVENT &&
                           event.window.event == SDL_WINDOWEVENT_RESIZED &&
                           !fullscreen) {
                    int resizedWidth = event.window.data1;
                    int resizedHeight = event.window.data2;
                    if (resizedWidth > 0 && resizedHeight > 0) {
                        if (resizedWidth * 3 > resizedHeight * 4) {
                            resizedWidth = resizedHeight * 4 / 3;
                        } else {
                            resizedHeight = resizedWidth * 3 / 4;
                        }
                        int currentWidth = 0;
                        int currentHeight = 0;
                        SDL_GetWindowSize(window, &currentWidth, &currentHeight);
                        if (resizedWidth != currentWidth ||
                            resizedHeight != currentHeight) {
                            SDL_SetWindowSize(window, resizedWidth, resizedHeight);
                        }
                    }
                } else if (event.type == SDL_WINDOWEVENT &&
                           event.window.event == SDL_WINDOWEVENT_FOCUS_LOST &&
                           menuState == MenuState::Playing) {
                    setMouseCapture(false);
                    menuState = MenuState::Paused;
                    selectedButton = 0;
                } else if (event.type == SDL_KEYDOWN &&
                           event.key.repeat == 0 &&
                           event.key.keysym.scancode == SDL_SCANCODE_ESCAPE) {
                    if (menuState == MenuState::Playing) {
                        setMouseCapture(false);
                        menuState = MenuState::Paused;
                        selectedButton = 0;
                    } else if (menuState == MenuState::Settings) {
                        menuState = settingsReturn;
                        selectedButton = 0;
                    } else if (menuState == MenuState::Paused) {
                        applyAction(MenuAction::Resume);
                    } else {
                        running = false;
                    }
                } else if (event.type == SDL_KEYDOWN && event.key.repeat == 0 &&
                           menuState == MenuState::Playing &&
                           event.key.keysym.scancode == SDL_SCANCODE_SPACE &&
                           player.grounded && player.y >= kWaterLevel) {
                    player.verticalVelocity = 8.0f;
                    player.grounded = false;
                } else if (event.type == SDL_KEYDOWN && event.key.repeat == 0 &&
                           menuState != MenuState::Playing) {
                    int width = 0;
                    int height = 0;
                    SDL_GL_GetDrawableSize(window, &width, &height);
                    const Viewport viewport = calculateViewport(width, height);
                    const auto buttons = menuButtons(menuState, quality, fullscreen,
                                                     viewport.width, viewport.height);
                    if (event.key.keysym.scancode == SDL_SCANCODE_UP &&
                        !buttons.empty()) {
                        selectedButton =
                            (selectedButton + buttons.size() - 1) % buttons.size();
                    } else if (event.key.keysym.scancode == SDL_SCANCODE_DOWN &&
                               !buttons.empty()) {
                        selectedButton = (selectedButton + 1) % buttons.size();
                    } else if ((event.key.keysym.scancode == SDL_SCANCODE_LEFT ||
                                event.key.keysym.scancode == SDL_SCANCODE_RIGHT) &&
                               menuState == MenuState::Settings &&
                               selectedButton == 0) {
                        applyAction(MenuAction::CycleQuality);
                    } else if ((event.key.keysym.scancode == SDL_SCANCODE_RETURN ||
                                event.key.keysym.scancode == SDL_SCANCODE_KP_ENTER ||
                                event.key.keysym.scancode == SDL_SCANCODE_SPACE) &&
                               !buttons.empty()) {
                        applyAction(buttons[selectedButton % buttons.size()].action);
                    }
                } else if (event.type == SDL_MOUSEMOTION) {
                    if (menuState == MenuState::Playing) {
                        player.yaw -= static_cast<float>(event.motion.xrel) * 0.0025f;
                        player.cameraPitch = std::clamp(
                            player.cameraPitch +
                                static_cast<float>(event.motion.yrel) * 0.0025f,
                            0.08f, 0.78f);
                    } else {
                        int width = 0;
                        int height = 0;
                        int windowWidth = 0;
                        int windowHeight = 0;
                        SDL_GL_GetDrawableSize(window, &width, &height);
                        SDL_GetWindowSize(window, &windowWidth, &windowHeight);
                        const Viewport viewport = calculateViewport(width, height);
                        const Vec3 mouse = windowToViewport(
                            event.motion.x, event.motion.y, windowWidth, windowHeight,
                            width, height, viewport);
                        const auto buttons = menuButtons(
                            menuState, quality, fullscreen,
                            viewport.width, viewport.height);
                        for (std::size_t i = 0; i < buttons.size(); ++i) {
                            const MenuButton& button = buttons[i];
                            if (mouse.x >= button.x &&
                                mouse.x <= button.x + button.width &&
                                mouse.y >= button.y &&
                                mouse.y <= button.y + button.height) {
                                selectedButton = i;
                            }
                        }
                    }
                } else if (event.type == SDL_MOUSEBUTTONDOWN &&
                           event.button.button == SDL_BUTTON_LEFT &&
                           menuState != MenuState::Playing) {
                    int width = 0;
                    int height = 0;
                    int windowWidth = 0;
                    int windowHeight = 0;
                    SDL_GL_GetDrawableSize(window, &width, &height);
                    SDL_GetWindowSize(window, &windowWidth, &windowHeight);
                    const Viewport viewport = calculateViewport(width, height);
                    const Vec3 mouse = windowToViewport(
                        event.button.x, event.button.y, windowWidth, windowHeight,
                        width, height, viewport);
                    const auto buttons = menuButtons(menuState, quality, fullscreen,
                                                     viewport.width, viewport.height);
                    for (std::size_t i = 0; i < buttons.size(); ++i) {
                        const MenuButton& button = buttons[i];
                        if (mouse.x >= button.x &&
                            mouse.x <= button.x + button.width &&
                            mouse.y >= button.y &&
                            mouse.y <= button.y + button.height) {
                            selectedButton = i;
                            applyAction(button.action);
                            break;
                        }
                    }
                }
            }

            const Uint64 currentCounter = SDL_GetPerformanceCounter();
            const float deltaSeconds = std::min(
                static_cast<float>(currentCounter - previousCounter) /
                    static_cast<float>(SDL_GetPerformanceFrequency()),
                0.05f);
            previousCounter = currentCounter;

            if (menuState == MenuState::Playing) {
                const float distance = renderDistance(quality);
                updatePlayer(player, *world, SDL_GetKeyboardState(nullptr), deltaSeconds);
                world->expandNear(player.x, player.z, distance);
                timeOfDay = std::fmod(timeOfDay + deltaSeconds, kDayLengthSeconds);
                if (deltaSeconds > 0.0f) {
                    const float instantaneousFps = 1.0f / deltaSeconds;
                    smoothedFps = smoothedFps == 0.0f
                                      ? instantaneousFps
                                      : smoothedFps * 0.9f + instantaneousFps * 0.1f;
                }
            }

            int width = 0;
            int height = 0;
            SDL_GL_GetDrawableSize(window, &width, &height);
            const Viewport viewport = calculateViewport(width, height);
            const float distance = renderDistance(quality);
            const Vec3 eye = cameraPosition(player, *world);
            const bool underwater = eye.y < kWaterLevel;
            glDisable(GL_SCISSOR_TEST);
            glViewport(0, 0, width, height);
            glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
            glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
            configureCamera(player, *world, viewport, timeOfDay, distance,
                            underwater);
            glEnable(GL_SCISSOR_TEST);
            glScissor(viewport.x, viewport.y, viewport.width, viewport.height);
            glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
            world->render(player.x, player.z, distance);
            renderTrees(*world, player.x, player.z, distance, daylightAt(timeOfDay));
            drawPlayer(player, static_cast<double>(SDL_GetTicks()) / 1000.0);
            renderWater(*world);
            if (underwater) {
                drawUnderwaterTint(viewport.width, viewport.height);
            }
            if (isHeadUnderwater(player)) {
                drawAirMeter(viewport.width, viewport.height, player.airSeconds);
            }
            drawHealthMeter(viewport.width, viewport.height, player.health);
            if (debugOverlay && menuState == MenuState::Playing) {
                drawDebugOverlay(viewport.width, viewport.height, player, *world, smoothedFps,
                                 deltaSeconds * 1000.0f, timeOfDay, distance,
                                 generatedCaves, generationMilliseconds);
            }
            const auto buttons =
                menuButtons(menuState, quality, fullscreen,
                            viewport.width, viewport.height);
            drawMenuOverlay(menuState, buttons, selectedButton,
                            viewport.width, viewport.height);
            glDisable(GL_SCISSOR_TEST);
            SDL_GL_SwapWindow(window);
        }

        setMouseCapture(false);
        world->releaseRenderCache();
        SDL_GL_DeleteContext(context);
        SDL_DestroyWindow(window);
        SDL_Quit();
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        if (context != nullptr) {
            SDL_GL_DeleteContext(context);
        }
        if (window != nullptr) {
            SDL_DestroyWindow(window);
        }
        SDL_Quit();
        return 1;
    }

    return 0;
}
