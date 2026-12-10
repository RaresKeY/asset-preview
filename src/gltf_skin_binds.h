#pragma once

#include <vtkGLTFDocumentLoader.h>
#include <vtkMatrix4x4.h>
#include <vtkNew.h>

namespace preview {
inline bool prepareGltfSkinBinds(vtkGLTFDocumentLoader* loader) {
    const auto model=loader->GetInternalModel();
    if(!model) return false;
    for(auto& skin:model->Skins) {
        // glTF defaults each omitted inverse bind to identity. VTK 9.7
        // creates just one identity and indexes the array once per joint.
        if(skin.InverseBindMatricesAccessorId<0 && skin.InverseBindMatrices.size()!=skin.Joints.size()) {
            vtkNew<vtkMatrix4x4> identity;
            skin.InverseBindMatrices.assign(skin.Joints.size(),identity.GetPointer());
        }
        if(skin.InverseBindMatrices.size()!=skin.Joints.size()) return false;
        for(int joint:skin.Joints)
            if(joint<0 || size_t(joint)>=model->Nodes.size() || !model->Nodes[joint].GlobalTransform) return false;
    }
    for(const auto& node:model->Nodes)
        if(node.Skin>=0 && size_t(node.Skin)>=model->Skins.size()) return false;
    return true;
}
}
