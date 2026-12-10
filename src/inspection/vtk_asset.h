#pragma once

#include "../gltf_skin_binds.h"
#include <vtkActor.h>
#include <vtkFloatArray.h>
#include <vtkGLTFDocumentLoader.h>
#include <vtkGLTFImporter.h>
#include <vtkPointData.h>
#include <vtkPolyData.h>
#include <vtkPolyDataMapper.h>
#include <vtkShaderProperty.h>
#include <vtkTransform.h>
#include <vtkUniforms.h>
#include <vtkWeightedTransformFilter.h>

namespace inspection {
using Gltf=vtkGLTFDocumentLoader;

// Keep VTK's native actors, materials and animation evaluator. In inspection,
// deformation must also reach the CPU mesh used by the cutter and cell picker.
class Importer final : public vtkGLTFImporter {
public:
    static Importer* New() { return new Importer; }
    vtkTypeMacro(Importer,vtkGLTFImporter);

    const Gltf::Model& model() const { return *this->Loader->GetInternalModel(); }
    const auto& nodeActors() const { return this->Actors; }

    bool evaluate(int clip,double time,bool interpolateHolds) {
        if(clip>=0) {
            if(previousClip>=0 && previousClip!=clip) this->Loader->ResetAnimation(previousClip);
            auto& animation=this->Loader->GetInternalModel()->Animations.at(size_t(clip));
            using Mode=Gltf::Animation::Sampler::InterpolationMode;
            std::vector<size_t> held;
            if(interpolateHolds) for(size_t i=0;i<animation.Samplers.size();++i) {
                auto& mode=animation.Samplers[i].Interpolation;
                if(mode==Mode::STEP) { held.push_back(i); mode=Mode::LINEAR; }
            }
            const bool ok=this->Loader->ApplyAnimation(float(time),clip);
            for(size_t i:held) animation.Samplers[i].Interpolation=Mode::STEP;
            if(!ok) return false;
            previousClip=clip;
        }
        this->Loader->BuildGlobalTransforms();
        return true;
    }

    void poseMeshes() {
        auto& asset=*this->Loader->GetInternalModel();
        for(const auto& [nodeIndex,actors]:this->Actors) {
            if(actors.empty()) continue;
            auto& node=asset.Nodes[nodeIndex];
            auto& mesh=asset.Meshes[node.Mesh];
            const auto& weights=node.Weights.empty() ? (node.InitialWeights.empty()?mesh.Weights:node.InitialWeights) : node.Weights;
            std::vector<vtkSmartPointer<vtkMatrix4x4>> joints;
            if(node.Skin>=0) Gltf::ComputeJointMatrices(asset,asset.Skins[node.Skin],node,joints);
            for(size_t i=0;i<actors.size();++i) {
                auto* actor=actors[i].GetPointer();
                auto* mapper=vtkPolyDataMapper::SafeDownCast(actor->GetMapper());
                actor->SetUserMatrix(node.GlobalTransform);
                const auto& primitive=mesh.Primitives[i];
                if(!mapper || (joints.empty() && primitive.Targets.empty())) continue;
                auto& rest=restInputs[actor];
                if(!rest) {
                    rest=mapper->GetInput();
                    auto* uniforms=actor->GetShaderProperty()->GetVertexCustomUniforms();
                    uniforms->RemoveUniform("jointMatrices");
                    uniforms->RemoveUniform("morphWeights");
                }
                vtkNew<vtkPolyData> posed;
                posed->ShallowCopy(rest);
                if(!weights.empty()) {
                    vtkNew<vtkPoints> points;
                    points->SetData(morph(rest->GetPoints()->GetData(),primitive,"POSITION",weights));
                    posed->SetPoints(points);
                    if(auto* normals=rest->GetPointData()->GetNormals())
                        posed->GetPointData()->SetNormals(morph(normals,primitive,"NORMAL",weights));
                    if(auto* tangents=rest->GetPointData()->GetTangents())
                        posed->GetPointData()->SetTangents(morph(tangents,primitive,"TANGENT",weights));
                }
                if(joints.empty()) { mapper->SetInputData(posed); continue; }
                vtkNew<vtkWeightedTransformFilter> skin;
                skin->SetInputData(posed);
                skin->SetTransformIndexArray("JOINTS_0");
                skin->SetWeightArray("WEIGHTS_0");
                // The filter expects at least one transform per influence slot.
                const int count=std::max(4,int(joints.size()));
                skin->SetNumberOfTransforms(count);
                for(int joint=0;joint<count;++joint) {
                    vtkNew<vtkTransform> transform;
                    if(joint<int(joints.size())) transform->SetMatrix(joints[joint]);
                    skin->SetTransform(transform,joint);
                }
                // VTK skins the active vector array. glTF tangents are the
                // active three-component tangent attribute in the mapper.
                if(auto* tangent=posed->GetPointData()->GetTangents();tangent && tangent->GetNumberOfComponents()==3)
                    posed->GetPointData()->SetVectors(tangent);
                skin->Update();
                auto* result=vtkPolyData::SafeDownCast(skin->GetOutput());
                if(!result || result->GetNumberOfPoints()!=rest->GetNumberOfPoints()) continue;
                if(posed->GetPointData()->GetVectors()==posed->GetPointData()->GetTangents()) {
                    if(auto* tangent=result->GetPointData()->GetVectors()) result->GetPointData()->SetTangents(tangent);
                }
                mapper->SetInputData(result);
            }
        }
    }

protected:
    int ImportBegin() override {
        return this->Superclass::ImportBegin() && preview::prepareGltfSkinBinds(this->Loader);
    }

private:
    static vtkSmartPointer<vtkDataArray> morph(vtkDataArray* base,const Gltf::Primitive& primitive,
                                             const char* attribute,const std::vector<float>& weights) {
        vtkSmartPointer<vtkDataArray> out=base;
        for(size_t i=0;i<std::min(weights.size(),primitive.Targets.size());++i) {
            if(weights[i]==0) continue;
            const auto& values=primitive.Targets[i].AttributeValues;
            const auto delta=values.find(attribute);
            if(delta==values.end() || delta->second->GetNumberOfTuples()!=base->GetNumberOfTuples()) continue;
            if(out==base) {
                out.TakeReference(base->NewInstance());
                out->DeepCopy(base);
            }
            const int components=std::min(base->GetNumberOfComponents(),delta->second->GetNumberOfComponents());
            for(vtkIdType vertex=0;vertex<base->GetNumberOfTuples();++vertex)
                for(int component=0;component<components;++component)
                    out->SetComponent(vertex,component,out->GetComponent(vertex,component)+weights[i]*delta->second->GetComponent(vertex,component));
        }
        return out;
    }

    int previousClip=-1;
    std::map<vtkActor*,vtkSmartPointer<vtkPolyData>> restInputs;
};
}
