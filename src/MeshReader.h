#pragma once

namespace vreload
{
    /**
     * Reads the shape of a mesh in the game: where its surface is, to glow over it or to measure it.
     */
    class MeshReader
    {
    public:
        /**
         * A shape's triangles, three corners each in the shape's own space, from the copy of its mesh the engine keeps in
         * memory; empty when it keeps none, and for a skinned mesh.
         */
        static std::vector<RE::NiPoint3> readTriangles(RE::BSTriShape* shape);
    };
}
