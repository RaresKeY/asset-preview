#pragma once

#ifdef ASSET_PREVIEW_GLTF_PIXELS
#include <vtkActor.h>
#include <vtkActorCollection.h>
#include <vtkProperty.h>
#include <vtkRenderer.h>
#include <vtkSmartPointer.h>
#include <vtkTexture.h>
#include <vtkWeakPointer.h>
#include <utility>
#include <vector>
#endif

namespace preview {
class ModelTextureBindings {
public:
#ifdef ASSET_PREVIEW_GLTF_PIXELS
    // The F3D window API doesn't expose its renderer. The native reader
    // adapters report the renderer used by the current serialized import.
    static void reportRenderer(vtkRenderer* renderer) { importRenderer=renderer; }
    static ModelTextureBindings takeImported() {
        ModelTextureBindings result;
        result.renderer=std::exchange(importRenderer,{});
        return result;
    }
    bool available() const { return renderer.GetPointer()!=nullptr; }
    void remember() {
        if (!renderer) return;
        auto* actors=renderer->GetActors();
        vtkCollectionSimpleIterator cursor;
        actors->InitTraversal(cursor);
        while (auto* actor=actors->GetNextActor(cursor)) {
            auto* property=actor->GetProperty();
            // These are the bindings F3D clears for its empty-path options.
            for (const char* name : {"albedoTex","normalTex","materialTex","emissiveTex","matcap"}) {
                if (auto* texture=property->GetTexture(name))
                    saved.push_back({property,name,texture});
            }
        }
    }
    void restore() {
        for (const auto& binding : saved) {
            if (binding.property) binding.property->SetTexture(binding.name,binding.texture);
        }
        saved.clear();
    }
private:
    struct Binding {
        vtkWeakPointer<vtkProperty> property;
        const char* name;
        vtkSmartPointer<vtkTexture> texture;
    };
    inline static thread_local vtkWeakPointer<vtkRenderer> importRenderer;
    vtkWeakPointer<vtkRenderer> renderer;
    std::vector<Binding> saved;
#else
    static ModelTextureBindings takeImported() { return {}; }
    bool available() const { return false; }
    void remember() {}
    void restore() {}
#endif
};
}
