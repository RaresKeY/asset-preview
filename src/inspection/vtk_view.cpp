#include "vtk_view.h"
#include "../gl_framebuffer.h"
#include "vtk_source.h"
#include "part_images.h"
#include "part_layout.h"
#include "../animation_time.h"
#include "matching.h"
#include "../model_frame.h"
#include <QApplication>
#include <QColor>
#include <QJsonArray>
#include <QMouseEvent>
#include <QOpenGLContext>
#include <QOpenGLFunctions>
#include <QStyleHints>
#include <QWheelEvent>
#include <vtkActor.h>
#include <vtkAutoInit.h>
#include <vtkActorCollection.h>
#include <vtkAppendPolyData.h>
#include <vtkCleanPolyData.h>
#include <vtkClipPolyData.h>
#include <vtkContourTriangulator.h>
#include <vtkCutter.h>
#include <vtkFeatureEdges.h>
#include <vtkCallbackCommand.h>
#include <vtkCamera.h>
#include <vtkCellPicker.h>
#include <vtkCommand.h>
#include <vtkDataAssembly.h>
#include <vtkExternalOpenGLRenderWindow.h>
#include <vtkFloatArray.h>
#include <vtkGenericCell.h>
#include <vtkLight.h>
#include <vtkLightCollection.h>
#include <vtkLightKit.h>
#include <vtkMapper.h>
#include <vtkMatrix4x4.h>
#include <vtkNew.h>
#include <vtkOpenGLPolyDataMapper.h>
#include <vtkOpenGLState.h>
#include <vtkPlane.h>
#include <vtkPlaneCollection.h>
#include <vtkPointData.h>
#include <vtkPolyDataMapper.h>
#include <vtkPolyData.h>
#include <vtkProp3DCollection.h>
#include <vtkProperty.h>
#include <vtkRenderer.h>
#include <vtkReverseSense.h>
#include <vtkShaderProgram.h>
#include <vtkShaderProperty.h>
#include <vtkSphereSource.h>
#include <vtkSmartPointer.h>
#include <vtkTransform.h>
#include <vtkTransformFilter.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <limits>
#include <map>
#include <numbers>
#include <set>
#include <tuple>
#include <unordered_map>

VTK_MODULE_INIT(vtkRenderingOpenGL2);

namespace {
// VTK error macros can repeat once per malformed primitive. Suppress their
// process-global display only for a synchronous adapter call, then restore it.
// The caller receives one bounded error through the normal load/action path.
struct QuietVtk {
    vtkTypeBool prior=vtkObject::GetGlobalWarningDisplay();
    QuietVtk() { vtkObject::GlobalWarningDisplayOff(); }
    ~QuietVtk() { vtkObject::SetGlobalWarningDisplay(prior); }
};
QJsonArray triple(const double* d) { return {d[0],d[1],d[2]}; }
QJsonObject cameraJson(vtkCamera* camera) {
    return {{"position",triple(camera->GetPosition())},{"focal",triple(camera->GetFocalPoint())},{"up",triple(camera->GetViewUp())},
        {"angle",camera->GetViewAngle()},{"parallel_span",camera->GetParallelProjection()?2*camera->GetParallelScale():2*camera->GetDistance()*std::tan(camera->GetViewAngle()*std::numbers::pi/360)}};
}
bool vector3(const QJsonValue& value) {
    const auto a=value.toArray();
    return a.size()==3 && std::all_of(a.begin(),a.end(),[](const auto& v) { return v.isDouble() && std::isfinite(v.toDouble()); });
}
bool boundedVector3(const QJsonValue& value) {
    const auto a=value.toArray();
    return vector3(value) && std::all_of(a.begin(),a.end(),[](const auto& v) { return std::abs(v.toDouble())<=1e12; });
}
bool validCamera(const QJsonObject& c) {
    if(!boundedVector3(c["position"]) || !boundedVector3(c["focal"]) || !boundedVector3(c["up"])) return false;
    if((c.contains("angle") && !c["angle"].isDouble()) || (c.contains("parallel_span") && !c["parallel_span"].isDouble())) return false;
    double distance=0, up=0;
    for(int i=0;i<3;++i) { distance+=std::pow(c["position"].toArray()[i].toDouble()-c["focal"].toArray()[i].toDouble(),2); up+=std::pow(c["up"].toArray()[i].toDouble(),2); }
    const double angle=c["angle"].toDouble(30), span=c["parallel_span"].toDouble(1);
    return std::isfinite(distance) && distance>1e-18 && std::isfinite(up) && up>1e-18 && std::isfinite(angle) && angle>0 && angle<180 && std::isfinite(span) && span>0 && span<=1e12;
}
QString targetId(const QJsonValue& target) { return target.isObject()?target.toObject()["id"].toString():target.toString(); }
bool targetReference(const QJsonValue& target) { return target.isString() || (target.isObject() && target.toObject()["id"].isString()); }
bool boundedHidden(const QSet<QString>& hidden) {
    if(hidden.size()>8192) return false;
    qsizetype size=0;
    for(const auto& id:hidden) { size+=id.toUtf8().size()+4; if(size>128*1024) return false; }
    return true;
}
bool normalizeCuts(const QJsonArray& cuts,QJsonArray& result,QString& error) {
    if(cuts.size()>3) { error="Inspection view exceeds limits"; return false; }
    QSet<QString> axes;
    for(const auto& value:cuts) {
        const auto cut=value.toObject(); const QString axis=cut["axis"].toString(),keep=cut["keep"].toString("positive");
        if((axis!="x"&&axis!="y"&&axis!="z") || axes.contains(axis) || (keep!="positive"&&keep!="negative") ||
            !cut["position"].isDouble() || !std::isfinite(cut["position"].toDouble()) || std::abs(cut["position"].toDouble())>1e12 ||
            (cut.contains("enabled") && !cut["enabled"].isBool()) || (cut.contains("keep") && !cut["keep"].isString())) {
            error="Invalid clipping plane"; return false;
        }
        axes.insert(axis);
        result.append(QJsonObject{{"axis",axis},{"position",cut["position"]},{"keep",keep},{"enabled",cut["enabled"].toBool(true)}});
    }
    return true;
}
bool validDisplay(const QJsonValue& value,QString& error) {
    if(!value.isObject()) { error="Inspection display must be an object"; return false; }
    const auto display=value.toObject();
    for(const auto* key:{"part_colors","cap_cuts"}) if(display.contains(key) && !display[key].isBool()) {
        error="Inspection display toggles must be boolean"; return false;
    }
    if(display.contains("explosion") && (!display["explosion"].isDouble() || !std::isfinite(display["explosion"].toDouble()) ||
        display["explosion"].toDouble()<0 || display["explosion"].toDouble()>2)) {
        error="Part explosion must be between 0 and 2"; return false;
    }
    for(auto it=display.begin();it!=display.end();++it) if(it.key()!="part_colors" && it.key()!="cap_cuts" && it.key()!="explosion") {
        error="Unknown inspection display option"; return false;
    }
    return true;
}
void copyProperty(vtkProperty* destination,vtkProperty* source) {
    // VTK 9.7.1 DeepCopy copies texture pointers without registering them.
    // Use public scalar accessors and SetAllTextures to preserve ownership.
#define COPY_PROPERTY(field) destination->Set##field(source->Get##field())
    COPY_PROPERTY(Ambient); COPY_PROPERTY(AmbientColor); COPY_PROPERTY(Anisotropy); COPY_PROPERTY(AnisotropyRotation);
    COPY_PROPERTY(BackfaceCulling); COPY_PROPERTY(BaseIOR); COPY_PROPERTY(CoatColor); COPY_PROPERTY(CoatIOR);
    COPY_PROPERTY(CoatNormalScale); COPY_PROPERTY(CoatRoughness); COPY_PROPERTY(CoatStrength); COPY_PROPERTY(Color);
    COPY_PROPERTY(Diffuse); COPY_PROPERTY(DiffuseColor); COPY_PROPERTY(EdgeColor); COPY_PROPERTY(EdgeOpacity);
    COPY_PROPERTY(EdgeTint); COPY_PROPERTY(EdgeVisibility); COPY_PROPERTY(EdgeWidth); COPY_PROPERTY(EmissiveFactor);
    COPY_PROPERTY(FrontfaceCulling); COPY_PROPERTY(Interpolation); COPY_PROPERTY(Lighting); COPY_PROPERTY(LineStipplePattern);
    COPY_PROPERTY(LineStippleRepeatFactor); COPY_PROPERTY(LineWidth); COPY_PROPERTY(MaterialName); COPY_PROPERTY(Metallic);
    COPY_PROPERTY(NormalScale); COPY_PROPERTY(OcclusionStrength); COPY_PROPERTY(Opacity); COPY_PROPERTY(Point2DShape);
    COPY_PROPERTY(PointSize); COPY_PROPERTY(RenderLinesAsTubes); COPY_PROPERTY(RenderPointsAsSpheres); COPY_PROPERTY(Representation);
    COPY_PROPERTY(Roughness); COPY_PROPERTY(SelectionColor); COPY_PROPERTY(SelectionLineWidth); COPY_PROPERTY(SelectionPointSize);
    COPY_PROPERTY(Shading); COPY_PROPERTY(ShowTexturesOnBackface); COPY_PROPERTY(Specular); COPY_PROPERTY(SpecularColor);
    COPY_PROPERTY(SpecularPower); COPY_PROPERTY(UseLineWidthForEdgeThickness); COPY_PROPERTY(VertexColor); COPY_PROPERTY(VertexVisibility);
#undef COPY_PROPERTY
    destination->RemoveAllTextures(); destination->SetAllTextures(source->GetAllTextures());
}
}

struct InspectionVtkView::Scene {
    inspection::Source source;
    vtkSmartPointer<vtkExternalOpenGLRenderWindow> window;
    vtkSmartPointer<vtkRenderer> renderer;
    vtkSmartPointer<inspection::Importer> importer;
    QJsonArray clips;
    QString partImageOwner;
    inspection::PartImages partImages;
    int clip=-1;
    double duration=0,position=0,sample=-1;
    bool paused=true,eof=false,boundsUpdatePending=false;
    vtkSmartPointer<vtkCellPicker> picker;
    vtkSmartPointer<vtkLightKit> lights;
    std::vector<std::pair<vtkSmartPointer<vtkLight>,double>> authoredLights;
    std::map<QString,std::vector<vtkActor*>> actors;
    std::map<vtkActor*,int> actorSources;
    std::map<vtkActor*,vtkSmartPointer<vtkProperty>> originalProperties;
    struct PartTransform {
        std::array<double,3> translation;
        vtkSmartPointer<vtkMatrix4x4> exploded;
    };
    std::map<vtkActor*,PartTransform> transforms;
    std::map<vtkActor*,vtkSmartPointer<vtkMatrix4x4>> originalWorldMatrices;
    std::map<QString,QColor> colors;
    std::map<QString,std::array<double,3>> explosionOffsets, offsets;
    QJsonObject display{{"part_colors",true},{"explosion",0.0},{"cap_cuts",true}};
    struct Cap {
        QString id;
        vtkSmartPointer<vtkPolyData> input;
        vtkSmartPointer<vtkActor> actor;
        bool hasFaces=false;
    };
    std::vector<Cap> caps;
    std::map<vtkActor*,QString> capTargets;
    bool capsPrepared=false;
    int closedParts=0,openParts=0,capTriangles=0,capBuilds=0;
    std::vector<int> parts;
    QHash<QString,int> partIndex;
    QSet<QString> hidden;
    std::vector<QSet<QString>> undo;
    QJsonArray cuts;
    std::array<vtkSmartPointer<vtkPlane>,3> planes;
    std::array<bool,3> activeCuts{};
    float capDepth[3][4]{};
    vtkSmartPointer<vtkPlaneCollection> clippingPlanes;
    QString highlighted;
    std::vector<vtkSmartPointer<vtkActor>> markers;
    struct MarkerTarget { int node; QJsonObject anchor; };
    std::map<vtkActor*,MarkerTarget> markerPositions;
    QJsonObject home, defaults;
    double bounds[6]{-1,1,-1,1,-1,1};
    int unmapped=0;
    int mappingComparisons=0;
    int mappingStepsRemaining=1000000;
    int cutPlaneUpdates=0,cutMapperBindings=0,selectionActorUpdates=0;

    double extent() const {
        double size=0; for(int i=0;i<3;++i) size=std::max(size,bounds[i*2+1]-bounds[i*2]);
        return size;
    }
    void clippingRange() { renderer->ResetCameraClippingRange(); }

    void positionMarkers() {
        vtkNew<vtkGenericCell> cell;
        for(const auto& [marker,target]:markerPositions) {
            const auto& node=source.nodes[target.node];
            const auto id=node.target["id"].toString();
            const auto& offset=offsets.at(id);
            const auto point=target.anchor["position_local"].toArray();
            const auto& sourceActors=importer->nodeActors().at(node.index);
            auto* source=sourceActors.front().GetPointer();
            const int primitive=target.anchor["primitive"].toInt(-1);
            double local[4]{point[0].toDouble(),point[1].toDouble(),point[2].toDouble(),1};
            if(primitive>=0) {
                if(size_t(primitive)>=sourceActors.size()) { marker->VisibilityOff(); continue; }
                source=sourceActors[primitive];
                const auto cellId=target.anchor["cell"].toInteger(-1);
                auto* data=source->GetMapper()->GetInput();
                if(!data || cellId<0 || cellId>=data->GetNumberOfCells()) { marker->VisibilityOff(); continue; }
                data->GetCell(cellId,cell);
                const auto count=cell->GetNumberOfPoints();
                int sub=target.anchor["sub_id"].toInt(-1);
                const auto parametric=target.anchor["pcoords"].toArray();
                if(count<1 || count>16384 || sub<0 || sub>std::max<vtkIdType>(0,count-3) || parametric.size()!=3) {
                    marker->VisibilityOff(); continue;
                }
                std::vector<double> weights(size_t(count),0);
                double coordinate[3]{parametric[0].toDouble(),parametric[1].toDouble(),parametric[2].toDouble()};
                cell->EvaluateLocation(sub,coordinate,local,weights.data());
            }
            double world[4]; originalWorldMatrices.at(source)->MultiplyPoint(local,world);
            marker->SetPosition(world[0]+offset[0],world[1]+offset[1],world[2]+offset[2]);
            marker->SetVisibility(!hidden.contains(id));
        }
    }


    void updateCapDepth() {
        // Transform each world plane into clip coordinates, then solve for
        // window depth as an affine function of the pixel position. All caps
        // on a plane now write identical depth, regardless of tessellation.
        vtkNew<vtkMatrix4x4> clipToWorld;
        auto* camera=renderer->GetActiveCamera();
        vtkMatrix4x4::Invert(camera->GetCompositeProjectionTransformMatrix(renderer->GetTiledAspectRatio(),0,1),clipToWorld);
        const auto* size=window->GetSize();
        for(int axis=0;axis<3;++axis) if(activeCuts[axis]) {
            const double origin=planes[axis]->GetOrigin()[axis];
            double plane[4];
            for(int j=0;j<4;++j) plane[j]=clipToWorld->GetElement(axis,j)-origin*clipToWorld->GetElement(3,j);
            auto& depth=capDepth[axis];
            depth[3]=0;
            if(plane[2]==0) continue; // Edge-on planes have no projected area.
            depth[0]=float(-2*plane[0]/(size[0]*plane[2]));
            depth[1]=float(-2*plane[1]/(size[1]*plane[2]));
            depth[2]=float((plane[0]+plane[1]-plane[3])/plane[2]);
            depth[3]=std::isfinite(depth[0]) && std::isfinite(depth[1]) && std::isfinite(depth[2]);
        }
    }

    QString pickedCap(const QString& nearest) const {
        // The cell picker reports all hits. Match the cap draw order when the
        // ray hits several caps at the same position, within double roundoff.
        const auto* point=picker->GetPickPosition();
        const double scale=std::max({std::abs(point[0]),std::abs(point[1]),std::abs(point[2]),renderer->GetActiveCamera()->GetClippingRange()[1]});
        const double tolerance=64*std::numeric_limits<double>::epsilon()*scale;
        auto* props=picker->GetProp3Ds();
        auto* positions=picker->GetPickedPositions();
        props->InitTraversal();
        QString winner=nearest;
        for(vtkIdType i=0;auto* prop=props->GetNextProp3D();++i) {
            auto cap=capTargets.find(vtkActor::SafeDownCast(prop));
            if(cap==capTargets.end() || cap->second<=winner) continue;
            double candidate[3]; positions->GetPoint(i,candidate);
            if(std::hypot(candidate[0]-point[0],candidate[1]-point[1],candidate[2]-point[2])<=tolerance) winner=cap->second;
        }
        return winner;
    }

    // Prepare cap-only geometry lazily. Exact welding joins duplicated UV and
    // material seams; open/nonmanifold meshes never receive invented interiors.
    void prepareCaps() {
        // A new pose changes the section inputs. Retain the same actors and
        // shaders when the set of closed components is unchanged.
        auto previous=std::move(caps);
        auto reusable=previous.begin();
        closedParts=0; openParts=0; capsPrepared=true;
        vtkIdType budget=2000000;
        auto closed=[&](vtkPolyData* data) -> vtkSmartPointer<vtkPolyData> {
            if(!data || data->GetNumberOfPolys()==0 || data->GetNumberOfCells()>500000 || data->GetNumberOfCells()>budget) return {};
            vtkNew<vtkCleanPolyData> clean;
            clean->SetInputData(data); clean->SetTolerance(0); clean->Update();
            vtkNew<vtkFeatureEdges> edges;
            edges->SetInputConnection(clean->GetOutputPort()); edges->BoundaryEdgesOn(); edges->NonManifoldEdgesOn();
            edges->FeatureEdgesOff(); edges->ManifoldEdgesOff(); edges->Update();
            if(edges->GetOutput()->GetNumberOfCells()) return {};
            return clean->GetOutput();
        };
        auto add=[&](const QString& id,vtkPolyData* data) {
            budget-=data->GetNumberOfCells();
            Cap cap; cap.id=id; cap.input=data;
            while(reusable!=previous.end() && reusable->id<id) ++reusable;
            if(reusable!=previous.end() && reusable->id==id) {
                cap.actor=(reusable++)->actor;
                caps.push_back(std::move(cap));
                return;
            }
            vtkNew<vtkOpenGLPolyDataMapper> mapper; mapper->ScalarVisibilityOff();
            mapper->MapDataArrayToVertexAttribute("capAxis", "cap_axis", vtkDataObject::FIELD_ASSOCIATION_POINTS, 0);
            vtkNew<vtkCallbackCommand> uniforms;
            uniforms->SetClientData(this);
            uniforms->SetCallback([](vtkObject*,unsigned long,void* client,void* data) {
                static_cast<vtkShaderProgram*>(data)->SetUniform4fv("capDepth",3,static_cast<Scene*>(client)->capDepth);
            });
            mapper->AddObserver(vtkCommand::UpdateShaderEvent,uniforms);
            cap.actor=vtkSmartPointer<vtkActor>::New(); cap.actor->SetMapper(mapper);
            auto* shader=cap.actor->GetShaderProperty();
            shader->AddVertexShaderReplacement("//VTK::PositionVC::Dec",true,
                "//VTK::PositionVC::Dec\nin float capAxis;\nflat out int sectionAxis;\n",false);
            shader->AddVertexShaderReplacement("//VTK::PositionVC::Impl",true,
                "//VTK::PositionVC::Impl\nsectionAxis = int(capAxis);\n",false);
            shader->AddFragmentShaderReplacement("//VTK::PositionVC::Dec",true,
                "//VTK::PositionVC::Dec\nflat in int sectionAxis;\nuniform vec4 capDepth[3];\n",false);
            shader->AddFragmentShaderReplacement("//VTK::Depth::Impl",true,R"glsl(
                vec4 planeDepth = capDepth[sectionAxis];
                gl_FragDepth = planeDepth.w > 0.0
                    ? clamp(dot(planeDepth.xyz, vec3(gl_FragCoord.xy, 1.0)), 0.0, 1.0)
                    : gl_FragCoord.z;
            )glsl",false);
            cap.actor->GetProperty()->SetInterpolationToFlat(); cap.actor->GetProperty()->LightingOff();
            cap.actor->UseBoundsOff();
            caps.push_back(std::move(cap));
        };
        // Draw caps in source target order. With equal depth, the later cap
        // owns the overlap and retains that priority when selection changes.
        for(const auto& [id,items]:actors) {
            vtkIdType cells=0;
            for(auto* actor:items) if(actor->GetMapper()->GetInput()) cells+=actor->GetMapper()->GetInput()->GetNumberOfCells();
            if(cells>500000 || cells>budget) { ++openParts; continue; }
            vtkNew<vtkAppendPolyData> append;
            std::vector<vtkSmartPointer<vtkPolyData>> primitives;
            for(auto* actor:items) {
                auto* data=vtkPolyData::SafeDownCast(actor->GetMapper()->GetInput());
                if(!data) continue;
                vtkNew<vtkPolyData> shape;
                shape->SetPoints(data->GetPoints()); shape->SetPolys(data->GetPolys()); shape->SetStrips(data->GetStrips());
                shape->SetLines(data->GetLines()); shape->SetVerts(data->GetVerts());
                vtkNew<vtkTransform> transform; transform->SetMatrix(originalWorldMatrices.at(actor));
                vtkNew<vtkTransformFilter> world; world->SetTransform(transform); world->SetInputData(shape); world->Update();
                vtkSmartPointer<vtkPolyData> output=vtkPolyData::SafeDownCast(world->GetOutput());
                // A mirrored instance reverses geometric winding in world
                // space. Restore it so cavity contours retain their meaning.
                if(output && originalWorldMatrices.at(actor)->Determinant()<0) {
                    vtkNew<vtkReverseSense> reverse; reverse->SetInputData(output); reverse->ReverseCellsOn(); reverse->ReverseNormalsOff();
                    reverse->Update(); output=reverse->GetOutput();
                }
                if(output) { primitives.push_back(output); append->AddInputData(output); }
            }
            if(primitives.empty()) { ++openParts; continue; }
            if(primitives.size()>1) append->Update();
            auto* combined=primitives.size()==1?primitives.front().GetPointer():append->GetOutput();
            if(auto solid=closed(combined)) { add(id,solid); ++closedParts; }
            else {
                // A part can contain independent closed primitives that touch
                // at coincident faces. Cap those solids separately.
                int solids=0;
                if(primitives.size()>1) for(auto& primitive:primitives) if(auto solid=closed(primitive)) { add(id,solid); ++solids; }
                if(solids) ++closedParts;
                if(solids<int(primitives.size())) ++openParts;
            }
        }
        const bool sameActors=caps.size()==previous.size() && std::equal(caps.begin(),caps.end(),previous.begin(),
            [](const Cap& a,const Cap& b) { return a.actor==b.actor; });
        if(!sameActors) {
            for(const auto& cap:previous) renderer->RemoveActor(cap.actor);
            capTargets.clear();
            for(const auto& cap:caps) { renderer->AddActor(cap.actor); capTargets[cap.actor]=cap.id; }
        }
    }

    bool parseHidden(const QJsonArray& values,QSet<QString>& result,QString& error) const {
        if(values.size()>8192) { error="Inspection view exceeds limits"; return false; }
        for(const auto& value:values) {
            const QString id=targetId(value);
            if(!targetReference(value) || !actors.contains(id)) { error="Hidden target is unavailable in this model revision"; return false; }
            result.insert(id);
        }
        if(!boundedHidden(result)) { error="Hidden target state exceeds 128 KiB"; return false; }
        return true;
    }
    void rememberHidden(QSet<QString> prior) {
        undo.push_back(std::move(prior));
        if(undo.size()>100) undo.erase(undo.begin());
    }
    void resetFrame(const QJsonObject& settings,int width,int height) {
        const preview::ModelFrame frame(settings);
        auto* camera=renderer->GetActiveCamera();
        if(!home.isEmpty()) camera->SetViewAngle(home["angle"].toDouble(30));
        const auto direction=frame.direction("isometric");
        double center[3]; for(int i=0;i<3;++i) center[i]=(bounds[i*2]+bounds[i*2+1])*.5;
        camera->SetFocalPoint(center);
        camera->SetPosition(center[0]+direction[0],center[1]+direction[1],center[2]+direction[2]);
        camera->SetViewUp(frame.up[0],frame.up[1],frame.up[2]);
        // Keep the square comparison reference separate from viewport framing.
        window->SetSize(1024,1024); renderer->ResetCamera(bounds); home=cameraJson(camera);
        window->SetSize(width,height); renderer->ResetCamera(bounds); defaults=cameraJson(camera);
    }

    // The hierarchy provides flat_actor_id explicitly. Source matching uses
    // original labels, topology and world matrices, never collection ordering.
    bool map(QString& error) {
        auto* hierarchy=importer->GetSceneHierarchy();
        auto* collection=importer->GetImportedActors();
        if(!hierarchy || !collection) { error="The importer provides no source hierarchy"; return false; }
        auto sourceChildren=[&](int parent) -> const std::vector<int>& { return parent<0?source.roots:source.nodes[parent].children; };
        using Key=std::tuple<QString,int,size_t>;
        using Buckets=std::map<Key,std::vector<int>>;
        struct ImportedNode {
            QString label;
            std::vector<int> children;
            std::vector<vtkActor*> primitives;
            Buckets childGroups;
        };
        std::map<int,ImportedNode> imported;
        std::vector<int> pending{0};
        while(!pending.empty()) {
            const int id=pending.back(); pending.pop_back();
            if(imported.contains(id) || imported.size()>=1000000) { error="Importer hierarchy exceeds limits"; return false; }
            auto& node=imported[id];
            node.label=QString::fromUtf8(hierarchy->GetAttributeOrDefault(id,"label",hierarchy->GetNodeName(id)));
            for(int child:hierarchy->GetChildNodes(id,false)) {
                int actor=-1;
                if(hierarchy->GetAttribute(child,"flat_actor_id",actor)) {
                    if(actor>=0 && actor<collection->GetNumberOfItems())
                        node.primitives.push_back(vtkActor::SafeDownCast(collection->GetItemAsObject(actor)));
                } else { node.children.push_back(child); pending.push_back(child); }
            }
        }
        auto importedKey=[&](int id) { const auto& n=imported.at(id); return Key{n.label,int(n.primitives.size()),n.children.size()}; };
        for(auto& [id,node]:imported) {
            (void)id;
            for(int child:node.children) node.childGroups[importedKey(child)].push_back(child);
        }
        std::map<int,Buckets> sourceBuckets;
        auto buckets=[&](int parent) -> const Buckets& {
            auto [it,inserted]=sourceBuckets.try_emplace(parent);
            if(inserted) for(int id:sourceChildren(parent)) {
                const auto& n=source.nodes[id];
                it->second[{n.hierarchyName,n.primitives,n.children.size()}].push_back(id);
            }
            return it->second;
        };
        // A pair's exact result is reused for topology and both uniqueness
        // checks. Bucket keys only reject candidates; they never prove identity.
        std::unordered_map<uint64_t,bool> memo;
        bool exhausted=false;
        std::function<bool(int,int,int)> matches=[&](int src,int dst,int depth) {
            if(exhausted) return false;
            if(depth>256) { exhausted=true; return false; }
            const uint64_t pair=(uint64_t(uint32_t(src))<<32)|uint32_t(dst);
            if(const auto found=memo.find(pair);found!=memo.end()) return found->second;
            if(++mappingComparisons>1000000) { exhausted=true; return false; }
            const auto& node=source.nodes[src];
            const auto& target=imported.at(dst);
            auto result=[&](bool value) { memo.emplace(pair,value); return value; };
            if(importedKey(dst)!=Key{node.hierarchyName,node.primitives,node.children.size()}) return result(false);
            for(auto* actor:target.primitives) {
                if(!actor) return result(false);
                auto* matrix=actor->GetMatrix();
                for(int i=0;i<4;++i) for(int j=0;j<4;++j) {
                    const double a=node.world[i*4+j], b=matrix->GetElement(i,j);
                    if(!std::isfinite(b) || std::abs(a-b)>1e-6*std::max({1.0,std::abs(a),std::abs(b)})) return result(false);
                }
            }
            const auto& candidates=buckets(src);
            if(candidates.size()!=target.childGroups.size()) return result(false);
            for(const auto& [key,children]:target.childGroups) {
                const auto group=candidates.find(key);
                if(group==candidates.end() || group->second.size()!=children.size()) return result(false);
                const auto match=inspection::matchChildren(group->second,children,[&](int sourceChild,int child) {
                    const bool same=matches(sourceChild,child,depth+1);
                    return exhausted?inspection::MatchResult::Exhausted:same?inspection::MatchResult::Match:inspection::MatchResult::Mismatch;
                },mappingStepsRemaining);
                if(match==inspection::MatchResult::Exhausted) { exhausted=true; return false; }
                if(match==inspection::MatchResult::Mismatch) return result(false);
            }
            return result(true);
        };
        std::set<vtkActor*> assigned;
        bool invalidHierarchy=false;
        std::function<void(int,int)> join=[&](int srcParent,int hierarchyParent) {
            const auto& candidates=buckets(srcParent);
            const auto& dstChildren=imported.at(hierarchyParent).children;
            std::map<int,std::pair<int,int>> forward;
            std::map<int,int> reverse;
            for(int dst:dstChildren) {
                int match=-1, count=0;
                const auto group=candidates.find(importedKey(dst));
                if(group!=candidates.end()) for(int src:group->second) {
                    if(matches(src,dst,0)) { match=src; ++count; ++reverse[src]; }
                    if(exhausted) return;
                }
                forward[dst]={match,count};
            }
            for(int dst:dstChildren) {
                const auto [match,count]=forward.at(dst);
                if(count!=1 || reverse[match]!=1) continue;
                const auto& node=source.nodes[match];
                for(auto* actor:imported.at(dst).primitives) {
                    if(!assigned.insert(actor).second) { error="Importer hierarchy reuses a primitive actor"; invalidHierarchy=true; continue; }
                    actors[node.target["id"].toString()].push_back(actor);
                    actorSources[actor]=match;
                }
                join(match,dst);
                if(exhausted) return;
            }
        };
        join(-1,0);
        if(invalidHierarchy) return false;
        // An incomplete uniqueness check cannot establish any source identity.
        if(exhausted) { actors.clear(); actorSources.clear(); }
        for(int i=0;i<int(source.nodes.size());++i) if(source.nodes[i].primitives>0) {
            parts.push_back(i);
            partIndex.insert(source.nodes[i].target["id"].toString(),i);
            source.nodes[i].target["mapped"]=actors.contains(source.nodes[i].target["id"].toString());
        }
        unmapped=collection->GetNumberOfItems()-int(actorSources.size());
        collection->InitTraversal();
        while(auto* actor=collection->GetNextActor()) {
            vtkNew<vtkProperty> original; copyProperty(original,actor->GetProperty());
            originalProperties[actor]=original;
            vtkNew<vtkMatrix4x4> world;
            auto* user=actor->GetUserMatrix();
            auto& transform=transforms[actor];
            for(int i=0;i<3;++i) transform.translation[i]=user?user->GetElement(i,3):0;
            world->DeepCopy(actor->GetMatrix());
            originalWorldMatrices[actor]=world;
        }
        return true;
    }
};

InspectionVtkView::InspectionVtkView(QJsonObject cfg):config(std::move(cfg)) {
    setMinimumSize({100,100}); setCursor(Qt::OpenHandCursor);
    retainedView=config["inspection"].toObject()["view"].toObject();
    playbackTick.setSingleShot(true);
    playbackTick.setTimerType(Qt::PreciseTimer);
    connect(&playbackTick,&QTimer::timeout,this,[this] { if(isExposed()) update(); });
}
InspectionVtkView::~InspectionVtkView() {
    if(context()) disconnect(context(),nullptr,this,nullptr);
    cleanup();
}
void InspectionVtkView::cleanup() {
    playbackTick.stop(); playbackClock.invalidate();
    if(scene) {
        retainedView=state();
        if(context()) { makeCurrent(); scene->window->Finalize(); scene.reset(); doneCurrent(); }
        else scene.reset();
    }
    initialized=false;
}
void InspectionVtkView::initializeGL() {
    initialized=true;
    connect(context(),&QOpenGLContext::aboutToBeDestroyed,this,[this] { cleanup(); },Qt::DirectConnection);
    const auto* name=context()->functions()->glGetString(GL_RENDERER);
    rendererName=name?QString::fromUtf8(reinterpret_cast<const char*>(name)):"unknown";
    qInfo("Asset Preview inspection OpenGL renderer: %s",qPrintable(rendererName));
    QString error; const bool ok=load(error);
    if(loaded) loaded(ok,error);
}
bool InspectionVtkView::load(QString& error) {
    QuietVtk quiet;
    try {
        auto next=std::make_unique<Scene>();
        const QString path=config["path"].toString();
        if(!inspection::loadSource(path,next->source,error)) return false;
        next->window=vtkSmartPointer<vtkExternalOpenGLRenderWindow>::New();
        next->window->SetAutomaticWindowPositionAndResize(false);
        next->window->SetUseExternalContent(false);
        next->window->SetFrameBlitModeToBlitToCurrent();
        next->window->SetMultiSamples(0);
        next->window->SetSize(std::max(1,int(width()*devicePixelRatio())),std::max(1,int(height()*devicePixelRatio())));
        next->window->SetMapped(true);
        next->window->SetOwnContext(false);
        next->window->SetIsCurrent(true);
        next->window->SetSupportsOpenGL(1);
        vtkNew<vtkCallbackCommand> callbacks;
        callbacks->SetClientData(this);
        callbacks->SetCallback([](vtkObject*,unsigned long event,void* client,void* data) {
            auto* self=static_cast<InspectionVtkView*>(client);
            // Retain the caller's capture FBO (and Wayland EGL back buffer)
            // when VTK asks to activate the context that is already current.
            if(event==vtkCommand::WindowMakeCurrentEvent && QOpenGLContext::currentContext()!=self->context()) self->makeCurrent();
            if(event==vtkCommand::WindowIsCurrentEvent && data) *static_cast<bool*>(data)=QOpenGLContext::currentContext()==self->context();
            if(event==vtkCommand::WindowSupportsOpenGLEvent && data) *static_cast<int*>(data)=1;
            if(event==vtkCommand::WindowIsDirectEvent && data) *static_cast<int*>(data)=1;
        });
        for(auto event:{vtkCommand::WindowMakeCurrentEvent,vtkCommand::WindowIsCurrentEvent,vtkCommand::WindowSupportsOpenGLEvent,vtkCommand::WindowIsDirectEvent}) next->window->AddObserver(event,callbacks);
        next->window->OpenGLInit();
        next->renderer=vtkSmartPointer<vtkRenderer>::New();
        next->window->AddRenderer(next->renderer);
        next->importer=vtkSmartPointer<inspection::Importer>::New();
        next->importer->SetImportArmature(false);
        next->importer->SetFileName(path.toUtf8().constData());
        next->importer->SetRenderWindow(next->window);
        if(!next->importer->Update() || next->importer->GetImportedActors()->GetNumberOfItems()==0) { error="glTF importer could not load renderable geometry"; return false; }
        if(!next->map(error)) return false;
        const auto& asset=next->importer->model();
        for(size_t i=0;i<std::min(size_t(256),asset.Animations.size());++i) {
            auto name=QString::fromStdString(asset.Animations[i].Name).left(128);
            next->clips.append(name.isEmpty()?QString("Clip %1").arg(i+1):name);
        }
        if(!asset.Skins.empty() || !asset.Animations.empty() || std::any_of(asset.Meshes.begin(),asset.Meshes.end(),[](const auto& mesh) {
            return std::any_of(mesh.Primitives.begin(),mesh.Primitives.end(),[](const auto& primitive) { return !primitive.Targets.empty(); });
        })) next->importer->poseMeshes();
        auto* importedLights=next->importer->GetImportedLights();
        importedLights->InitTraversal();
        while(auto* light=importedLights->GetNextItem()) next->authoredLights.emplace_back(light,light->GetIntensity());
        if(!inspection::unchanged(path,next->source,error)) return false;
        next->renderer->ComputeVisiblePropBounds(next->bounds);
        if(next->bounds[0]>next->bounds[1] || !std::all_of(std::begin(next->bounds),std::end(next->bounds),[](double d) { return std::isfinite(d); })) {
            error="The model has no finite visible bounds"; return false;
        }
        const double extent=next->extent();
        std::vector<inspection::PartBounds> partBounds;
        partBounds.reserve(next->actors.size());
        for(const auto& [id,actors]:next->actors) {
            std::array<double,6> bounds{1e300,-1e300,1e300,-1e300,1e300,-1e300};
            for(auto* actor:actors) {
                const auto* actorBounds=actor->GetBounds();
                for(int i=0;i<3;++i) {
                    bounds[i*2]=std::min(bounds[i*2],actorBounds[i*2]);
                    bounds[i*2+1]=std::max(bounds[i*2+1],actorBounds[i*2+1]);
                }
            }
            partBounds.push_back({id,bounds});
            next->offsets[id]={0,0,0};
        }
        if(next->unmapped==0) next->explosionOffsets=inspection::explosionOffsets(partBounds,next->bounds,extent);
        next->colors=inspection::partColors(partBounds,next->bounds,extent);
        next->picker=vtkSmartPointer<vtkCellPicker>::New();
        next->picker->GetPickedPositions()->SetDataTypeToDouble();
        next->picker->SetTolerance(0.0005);
        next->picker->PickClippingPlanesOff();
        // Cell picking traverses the existing mapper datasets on demand. No
        // second mesh copy or unbounded locator/index is allocated.
        const auto saved=scene?state():retainedView;
        auto previous=std::move(scene);
        scene=std::move(next);
        selected.clear();
        options();
        scene->resetFrame(config["settings"].toObject(),std::max(1,int(width()*devicePixelRatio())),std::max(1,int(height()*devicePixelRatio())));
        const QString priorRevision=saved["revision"].toString();
        const bool changedRevision=!priorRevision.isEmpty() && (priorRevision!=scene->source.revision ||
            (!saved["dependency_revision"].toString().isEmpty() && saved["dependency_revision"].toString()!=scene->source.dependencyRevision));
        selected.clear(); selectedTarget={}; staleSelection.clear();
        if(changedRevision) {
            staleSelection=saved["selected"].toString();
            if(validCamera(saved["camera"].toObject())) restoreCamera(saved["camera"].toObject());
        } else {
            QString ignored;
            applyView(saved,ignored);
            if(saved["camera"].toObject().isEmpty() && validCamera(config["camera"].toObject())) restoreCamera(config["camera"].toObject());
        }
        if(!scene->clips.isEmpty() && scene->clip<0) {
            const auto settings=config["settings"].toObject();
            if(!updatePose(0,settings["animation"].toInt(),error)) {
                scene->window->Finalize(); scene=std::move(previous); return false;
            }
        }
        if(previous) previous->window->Finalize();
        scene->paused=config["settings"].toObject()["paused"].toBool(true) || scene->duration<=0;
        restartPlaybackClock();
        ++loads; changed(); update();
        return true;
    } catch(const std::exception& e) { error=QString::fromUtf8(e.what()).left(2048); return false; }
}
bool InspectionVtkView::reload(const QJsonObject& cfg,QString& error) {
    config=cfg;
    if(!initialized) { retainedView=config["inspection"].toObject()["view"].toObject(); return true; }
    makeCurrent(); const bool ok=load(error); doneCurrent(); update(); return ok;
}
void InspectionVtkView::settings(const QJsonObject& cfg) {
    const auto old=config["settings"].toObject(), next=cfg["settings"].toObject();
    const bool changedFrame=preview::frameChanged(old,next);
    const bool transport=old["animation"]!=next["animation"] || old["paused"]!=next["paused"] || old["loop"]!=next["loop"] ||
        old["animation_speed"]!=next["animation_speed"] || old["animation_stepped"]!=next["animation_stepped"] ||
        old["animation_fps"]!=next["animation_fps"] || old["animation_smooth_holds"]!=next["animation_smooth_holds"];
    if(scene && transport) advancePlayback();
    config=cfg;
    if(!scene) return;
    if(transport && !scene->clips.isEmpty()) {
        const int clip=std::clamp(next["animation"].toInt(),0,int(scene->clips.size())-1);
        const bool paused=next["paused"].toBool(true);
        const bool restart=clip!=scene->clip || (scene->eof && !paused);
        if(old["animation_smooth_holds"]!=next["animation_smooth_holds"]) scene->sample=-1;
        QString error;
        if(!updatePose(restart?0:scene->position,clip,error)) { if(loaded) loaded(false,error); return; }
        scene->paused=paused || scene->duration<=0;
        if(restart) scene->eof=false;
        restartPlaybackClock();
    }
    makeCurrent(); options();
    if(changedFrame) scene->resetFrame(config["settings"].toObject(),std::max(1,int(width()*devicePixelRatio())),std::max(1,int(height()*devicePixelRatio())));
    applySelection(); doneCurrent(); update(); rememberCamera();
}
bool InspectionVtkView::updatePose(double position,int index,QString& error) {
    if(!scene || scene->clips.isEmpty()) { error="No seekable animation in this model"; return false; }
    const int clip=std::clamp(index,0,int(scene->clips.size())-1);
    const double duration=scene->importer->model().Animations[clip].Duration;
    if(!std::isfinite(duration) || duration<0) { error="Invalid animation duration"; return false; }
    position=std::clamp(position,0.0,duration);
    const auto settings=config["settings"].toObject();
    const double sample=preview::animationSample(position,duration,settings["animation_stepped"].toBool(),settings["animation_fps"].toInt(12));
    if(sample!=scene->sample || clip!=scene->clip) {
        if(!scene->importer->evaluate(clip,sample,settings["animation_smooth_holds"].toBool())) { error="Could not evaluate glTF animation"; return false; }
        scene->importer->poseMeshes();
        bool boundsExpanded=false;
        for(const auto& [id,actors]:scene->actors) for(auto* actor:actors) {
            auto& base=scene->originalWorldMatrices.at(actor);
            base->DeepCopy(actor->GetMatrix());
            auto& transform=scene->transforms.at(actor);
            const auto offset=scene->offsets.at(id);
            for(int i=0;i<3;++i) transform.translation[i]=actor->GetUserMatrix()->GetElement(i,3);
            if(offset!=std::array<double,3>{}) {
                if(!transform.exploded) transform.exploded=vtkSmartPointer<vtkMatrix4x4>::New();
                transform.exploded->DeepCopy(actor->GetUserMatrix());
                for(int i=0;i<3;++i) transform.exploded->SetElement(i,3,transform.translation[i]+offset[i]);
                actor->SetUserMatrix(transform.exploded);
            }
            const auto* bounds=actor->GetBounds();
            for(int i=0;i<3;++i) {
                const double low=bounds[2*i]-offset[i], high=bounds[2*i+1]-offset[i];
                boundsExpanded|=low<scene->bounds[2*i] || high>scene->bounds[2*i+1];
                scene->bounds[2*i]=std::min(scene->bounds[2*i],low);
                scene->bounds[2*i+1]=std::max(scene->bounds[2*i+1],high);
            }
        }
        scene->boundsUpdatePending|=boundsExpanded;
        scene->positionMarkers();
        scene->capsPrepared=false;
        applyCaps();
        scene->clippingRange();
    }
    scene->sample=sample; scene->position=position; scene->duration=duration; scene->clip=clip;
    return true;
}
void InspectionVtkView::restartPlaybackClock() {
    playbackTick.stop(); playbackClock.invalidate();
    if(!scene || scene->paused || scene->duration<=0 || !isExposed()) return;
    playbackAnchor=scene->position; playbackClock.start();
}
void InspectionVtkView::advancePlayback() {
    if(!scene || !playbackClock.isValid()) return;
    const auto settings=config["settings"].toObject();
    const double at=playbackAnchor+playbackClock.nsecsElapsed()*1e-9*settings["animation_speed"].toDouble(1);
    const bool end=at>=scene->duration && !settings["loop"].toBool(true);
    QString error;
    if(!updatePose(end?scene->duration:std::fmod(at,scene->duration),scene->clip,error) || end) {
        scene->paused=true; scene->eof=end;
        restartPlaybackClock();
        QTimer::singleShot(0,this,[this] {
            if(scene && scene->paused && playbackSettingsRequested) playbackSettingsRequested({{"paused",true}});
        });
    }
}
void InspectionVtkView::schedulePlayback() {
    if(!scene || !playbackClock.isValid() || !isExposed()) return;
    const auto settings=config["settings"].toObject();
    const double elapsed=playbackClock.nsecsElapsed()*1e-9;
    double delay=(std::floor(elapsed*60)+1)/60-elapsed;
    if(settings["animation_stepped"].toBool()) {
        const int fps=settings["animation_fps"].toInt(12);
        const double speed=settings["animation_speed"].toDouble(1);
        const double at=std::fmod(playbackAnchor+elapsed*speed,scene->duration);
        const double boundary=std::min(scene->duration,(std::floor(preview::animationFrame(scene->position,fps))+1)/fps);
        delay=at<scene->position ? 0 : (boundary-at)/speed;
    }
    playbackTick.start(int(std::clamp(std::ceil(delay*1000),1.0,10000.0)));
}
bool InspectionVtkView::seek(double seconds,QString& error) {
    if(!scene || scene->duration<=0) { error="No seekable animation in this model"; return false; }
    if(!std::isfinite(seconds) || seconds<0) { error="Seek requires finite nonnegative seconds"; return false; }
    if(!updatePose(seconds,scene->clip,error)) return false;
    scene->eof=false;
    restartPlaybackClock(); update(); changed();
    if(playbackChanged) playbackChanged();
    return true;
}
bool InspectionVtkView::stepAnimation(int direction,int fps,QString& error) {
    if(!scene) { error="No seekable animation in this model"; return false; }
    return seek(preview::animationStep(scene->position,scene->duration,fps,direction),error);
}
void InspectionVtkView::options() {
    if(!scene) return;
    const auto s=config["settings"].toObject();
    const bool light=s["background"].toString()=="light";
    scene->renderer->SetBackground(light?.8:.075,light?.8:.09,light?.8:.115);
    scene->renderer->SetBackgroundAlpha(1.0);
    scene->renderer->GetActiveCamera()->SetParallelProjection(s["orthographic"].toBool());
    for(auto& [actor,original]:scene->originalProperties) { (void)original; styleActor(actor); }
    scene->highlighted=selected;
    if(!scene->lights && scene->renderer->GetLights()->GetNumberOfItems()==0) {
        scene->lights=vtkSmartPointer<vtkLightKit>::New();
        scene->lights->AddLightsToRenderer(scene->renderer);
    }
    if(scene->lights) scene->lights->SetKeyLightIntensity(config["settings"].toObject()["light"].toDouble(1.0));
    for(auto& [light,intensity]:scene->authoredLights) light->SetIntensity(intensity*config["settings"].toObject()["light"].toDouble(1.0));
}
void InspectionVtkView::resizeGL(int w,int h) {
    if(scene) scene->window->SetSize(std::max(1,int(w*devicePixelRatio())),std::max(1,int(h*devicePixelRatio())));
}
void InspectionVtkView::exposeEvent(QExposeEvent* event) {
    restartPlaybackClock();
    QOpenGLWindow::exposeEvent(event);
}
void InspectionVtkView::paintGL() {
    advancePlayback();
    paintFrame(defaultFramebufferObject());
    schedulePlayback();
    if(scene && !scene->clips.isEmpty() && (!playbackNotice.isValid() || playbackNotice.elapsed()>=100 || scene->eof)) {
        playbackNotice.start();
        if(scene->boundsUpdatePending) { scene->boundsUpdatePending=false; changed(); }
        if(playbackChanged) playbackChanged();
    }
}
void InspectionVtkView::paintFrame(GLuint framebuffer) {
    ++renders;
    auto* f=context()->functions();
    preview::bindColorFramebuffer(*context(),framebuffer);
    f->glViewport(0,0,int(width()*devicePixelRatio()),int(height()*devicePixelRatio()));
    f->glDisable(GL_SCISSOR_TEST); f->glEnable(GL_DEPTH_TEST); f->glDepthMask(GL_TRUE);
    f->glColorMask(GL_TRUE,GL_TRUE,GL_TRUE,GL_TRUE);
    f->glClearColor(.075f,.09f,.115f,1); f->glClearDepthf(1);
    f->glClear(GL_COLOR_BUFFER_BIT|GL_DEPTH_BUFFER_BIT|GL_STENCIL_BUFFER_BIT);
    if(scene) {
        QuietVtk quiet;
        auto* state=scene->window->GetState();
        state->Reset();
        vtkOpenGLState::ScopedglDepthFunc savedDepth(state);
        if(scene->capTriangles) {
            scene->updateCapDepth();
            state->vtkglDepthFunc(GL_LEQUAL);
        }
        scene->window->Render();
    }
}
QImage InspectionVtkView::snapshot() {
    return preview::captureFramebuffer(*this,[this](GLuint framebuffer) { paintFrame(framebuffer); });
}
QImage InspectionVtkView::inspectionImage(int index) {
    if(!scene || selected.isEmpty() || scene->partImageOwner!=selected || index<0 || size_t(index)>=scene->partImages.pages.size()) return {};
    const auto& page=scene->partImages.pages[index];
    return page.image?inspection::textureThumbnail(page.image,page.channel):inspection::uvThumbnail(page.mesh,page.uv);
}
QJsonObject InspectionVtkView::cameraState() const {
    if(!scene) return {};
    return cameraJson(scene->renderer->GetActiveCamera());
}
QJsonObject InspectionVtkView::cameraHome() const { return scene?scene->home:QJsonObject{}; }
void InspectionVtkView::restoreCamera(const QJsonObject& saved) {
    if(!scene || !validCamera(saved)) return;
    auto* c=scene->renderer->GetActiveCamera();
    const auto p=saved["position"].toArray(),f=saved["focal"].toArray(),u=saved["up"].toArray();
    c->SetPosition(p[0].toDouble(),p[1].toDouble(),p[2].toDouble());
    c->SetFocalPoint(f[0].toDouble(),f[1].toDouble(),f[2].toDouble());
    c->SetViewUp(u[0].toDouble(),u[1].toDouble(),u[2].toDouble());
    c->SetViewAngle(saved["angle"].toDouble(30));
    if(saved["parallel_span"].toDouble()>0) c->SetParallelScale(saved["parallel_span"].toDouble()*.5);
    scene->clippingRange();
}
void InspectionVtkView::rememberCamera(bool persist) {
    const auto saved=cameraState();
    if(!saved.isEmpty()) { config["camera"]=saved; if(inspectionChanged) inspectionChanged(saved,persist); }
    if(persist) changed();
}
void InspectionVtkView::setCameraState(const QJsonObject& saved) {
    config["camera"]=saved;
    if(scene) { restoreCamera(saved); update(); }
}
void InspectionVtkView::fit() {
    if(!scene) return;
    scene->renderer->ResetCamera(); update(); rememberCamera();
}
void InspectionVtkView::resetView() {
    if(!scene) return;
    restoreCamera(scene->defaults); update(); rememberCamera();
}
void InspectionVtkView::cameraView(const QString& view) {
    if(!scene) return;
    auto* c=scene->renderer->GetActiveCamera();
    const preview::ModelFrame frame(config["settings"].toObject());
    const auto direction=frame.direction(view),up=(view=="top"||view=="bottom")?-frame.front:frame.up;
    const double distance=c->GetDistance(); const auto* focal=c->GetFocalPoint();
    c->SetPosition(focal[0]+direction[0]*distance,focal[1]+direction[1]*distance,focal[2]+direction[2]*distance);
    c->SetViewUp(up[0],up[1],up[2]); scene->clippingRange();
    update(); rememberCamera();
}
void InspectionVtkView::orbit(double yawDelta,double pitchDelta) {
    auto* c=scene->renderer->GetActiveCamera();
    const bool zUp=config["settings"].toObject()["up_axis"].toString("y")=="z";
    const int horizontal=zUp?1:2,vertical=zUp?2:1;
    const auto* p=c->GetPosition(); const auto* f=c->GetFocalPoint();
    double d[3]{p[0]-f[0],p[1]-f[1],p[2]-f[2]}; const double radius=c->GetDistance();
    if(radius<1e-9) return;
    // atan2(x,y) on the XY floor runs opposite to azimuth about +Z.
    const double yaw=std::atan2(d[0],d[horizontal])+(zUp?-yawDelta:yawDelta);
    const double pitch=std::clamp(std::asin(std::clamp(d[vertical]/radius,-1.0,1.0))+pitchDelta,-std::numbers::pi*.49,std::numbers::pi*.49);
    d[0]=radius*std::cos(pitch)*std::sin(yaw); d[horizontal]=radius*std::cos(pitch)*std::cos(yaw); d[vertical]=radius*std::sin(pitch);
    c->SetPosition(f[0]+d[0],f[1]+d[1],f[2]+d[2]); c->SetViewUp(0,zUp?0:1,zUp?1:0);
}
QJsonObject InspectionVtkView::state() const {
    if(!scene) return {{"supported",true},{"loaded",false}};
    QJsonArray hidden,bounds;
    auto hiddenIds=scene->hidden.values(); std::sort(hiddenIds.begin(),hiddenIds.end());
    for(const auto& id:hiddenIds) hidden.append(id);
    for(double d:scene->bounds) bounds.append(d);
    QJsonObject result{{"supported",true},{"loaded",true},{"backend","vtk-gltf"},{"revision",scene->source.revision},
        {"dependency_revision",scene->source.dependencyRevision},{"selected",selected},{"selection",selectedTarget},
        {"camera",cameraState()},{"cuts",scene->cuts},{"hidden",hidden},{"bounds",bounds},{"part_count",int(scene->parts.size())},
        {"display",scene->display},{"sections",QJsonObject{{"prepared",scene->capsPrepared},{"closed_parts",scene->closedParts},{"open_parts",scene->openParts},{"triangles",scene->capTriangles}}},
        {"orthographic",bool(scene->renderer->GetActiveCamera()->GetParallelProjection())},
        {"mapped_actors",int(scene->actorSources.size())},{"unmapped_actors",scene->unmapped},
        {"capabilities",QJsonObject{{"select",true},{"pick",true},{"hide",!scene->actors.empty()},{"cuts",true},{"pins",true},
            {"identity",scene->unmapped==0?"exact":"partial"},{"isolate",scene->unmapped==0 && !scene->actors.empty()},
            {"part_colors",true},{"explosion",scene->unmapped==0 && !scene->actors.empty()},{"cap_cuts",true},
            {"grid",false},{"axes",false},{"studio_lighting",false},{"edges",true},{"materials",true},{"textures",true},{"orthographic",true},
            {"transparent_pick","frontmost pickable geometry, transparent surfaces are eligible"},
            {"lighting","authored lights or VTK light kit"},{"picker_index_bytes",0}}}};
    if(!staleSelection.isEmpty()) result["stale_selection"]=staleSelection;
    if(!selected.isEmpty() && scene->partIndex.contains(selected)) {
        if(scene->partImageOwner!=selected) {
            scene->partImageOwner=selected;
            scene->partImages=inspection::describePart(scene->importer->model(),scene->source.nodes[scene->partIndex.value(selected)].index);
        }
        QJsonArray pages;
        for(const auto& page:scene->partImages.pages) pages.append(page.description);
        result["part_details"]=QJsonObject{{"triangles",scene->partImages.triangles},{"map_count",scene->partImages.maps},
            {"uv_sets",scene->partImages.uvSets},{"images",pages}};
    }
    if(scene->clip>=0) result["animation_pose"]=QJsonObject{{"clip",scene->clip},{"seconds",scene->position}};
    return result;
}
void InspectionVtkView::changed() { if(inspectionEvent) inspectionEvent(state()); }
QJsonObject InspectionVtkView::metrics() const {
    QJsonObject result{{"loads",loads},{"renders",renders},{"picks",picks},{"engine",bool(scene)},
        {"renderer",rendererName},{"backend","vtk-gltf"},{"picker_index_bytes",0}};
    result["triangles"]=scene && scene->source.triangles?QJsonValue(*scene->source.triangles):QJsonValue(QJsonValue::Null);
    if(scene) {
        if(!scene->clips.isEmpty()) {
            result["animations"]=scene->clips; result["animation"]=scene->clip;
            result["position"]=scene->position; result["duration"]=scene->duration;
            result["sample_position"]=scene->sample; result["paused"]=scene->paused;
            result["eof"]=scene->eof; result["seekable"]=scene->duration>0;
            result["animation_timer"]=playbackTick.isActive();
        }
        result["camera"]=cameraState(); result["parts"]=int(scene->parts.size()); result["unmapped_actors"]=scene->unmapped;
        result["revision"]=scene->source.revision; result["mapping_comparisons"]=scene->mappingComparisons;
        result["mapping_match_steps"]=1000000-scene->mappingStepsRemaining;
        result["cut_plane_updates"]=scene->cutPlaneUpdates; result["cut_mapper_bindings"]=scene->cutMapperBindings;
        result["selection_actor_updates"]=scene->selectionActorUpdates;
        result["cap_triangles"]=scene->capTriangles; result["cap_builds"]=scene->capBuilds;
        result["part_colors"]=scene->display["part_colors"]; result["explosion"]=scene->display["explosion"];
    }
    return result;
}
void InspectionVtkView::applyVisibility() {
    for(auto& [id,actors]:scene->actors) for(auto* actor:actors) actor->SetVisibility(!scene->hidden.contains(id));
    scene->positionMarkers();
    applySelection(); applyCaps(false); scene->clippingRange();
}
void InspectionVtkView::applyCuts() {
    std::array<bool,3> active{};
    bool changed=false;
    for(const auto& value:scene->cuts) {
        const auto cut=value.toObject(); if(!cut["enabled"].toBool(true)) continue;
        const QString axis=cut["axis"].toString(); const int index=axis=="x"?0:axis=="y"?1:2;
        active[index]=true;
        double normal[3]{},origin[3]{}; normal[index]=cut["keep"].toString()=="negative"?-1:1; origin[index]=cut["position"].toDouble();
        auto& plane=scene->planes[index];
        if(!plane) plane=vtkSmartPointer<vtkPlane>::New();
        if(!std::equal(normal,normal+3,plane->GetNormal()) || !std::equal(origin,origin+3,plane->GetOrigin())) {
            plane->SetNormal(normal); plane->SetOrigin(origin); ++scene->cutPlaneUpdates; changed=true;
        }
    }
    if(active!=scene->activeCuts) {
        if(!scene->clippingPlanes) {
            scene->clippingPlanes=vtkSmartPointer<vtkPlaneCollection>::New();
            std::set<vtkMapper*> mappers;
            for(const auto& [actor,original]:scene->originalProperties) {
                (void)original;
                if(auto* mapper=actor->GetMapper();mapper && mappers.insert(mapper).second) {
                    mapper->SetClippingPlanes(scene->clippingPlanes); ++scene->cutMapperBindings;
                }
            }
        }
        scene->clippingPlanes->RemoveAllItems();
        for(int i=0;i<3;++i) if(active[i]) scene->clippingPlanes->AddItem(scene->planes[i]);
        scene->activeCuts=active; changed=true;
    }
    // A collection does not aggregate the modification times of its items.
    if(changed && scene->clippingPlanes) scene->clippingPlanes->Modified();
    if(changed) applyCaps();
}
void InspectionVtkView::styleActor(vtkActor* actor) {
    const auto s=config["settings"].toObject();
    auto* p=actor->GetProperty(); copyProperty(p,scene->originalProperties.at(actor));
    p->SetEdgeVisibility(s["edges"].toBool());
    if(!s["textures"].toBool(true) || !s["materials"].toBool(true)) p->RemoveAllTextures();
    actor->GetMapper()->SetScalarVisibility(s["materials"].toBool(true));
    const auto source=scene->actorSources.find(actor);
    const QString id=source==scene->actorSources.end()?QString():scene->source.nodes[source->second].target["id"].toString();
    const bool highlight=!id.isEmpty() && selected==id;
    const bool partColors=scene->display["part_colors"].toBool();
    if(highlight || partColors || !s["materials"].toBool(true)) {
        const QColor color=highlight?QColor("#ffbf47"):partColors && scene->colors.contains(id)?scene->colors.at(id):QColor("#a6abb3");
        p->RemoveAllTextures(); actor->GetMapper()->ScalarVisibilityOff();
        p->SetColor(color.redF(),color.greenF(),color.blueF()); p->SetOpacity(1);
        p->SetInterpolationToPhong(); p->SetAmbient(.25); p->SetDiffuse(.75); p->SetSpecular(.12); p->SetSpecularPower(20);
        if(partColors && !highlight) { p->SetAmbient(.30); p->SetDiffuse(.62); p->SetSpecular(.035); }
        p->SetMetallic(0); p->SetRoughness(.8); p->SetEmissiveFactor(0,0,0);
        if(highlight) { p->EdgeVisibilityOn(); p->SetEdgeColor(.45,.22,.03); p->SetLineWidth(2); }
    }
}
void InspectionVtkView::applyDisplay(const QJsonObject& previous) {
    const bool moved=scene->display["explosion"]!=previous["explosion"];
    const bool colorsChanged=scene->display["part_colors"]!=previous["part_colors"];
    const bool fillChanged=scene->display["cap_cuts"]!=previous["cap_cuts"];
    if(moved) {
        const double explosion=scene->display["explosion"].toDouble();
        for(const auto& [id,actors]:scene->actors) {
            std::array<double,3> offset=scene->explosionOffsets.at(id);
            for(auto& value:offset) value*=explosion;
            if(offset!=scene->offsets.at(id)) {
                scene->offsets[id]=offset;
                for(auto* actor:actors) {
                    auto& transform=scene->transforms.at(actor);
                    if(!transform.exploded) {
                        // Importer matrices may be shared by multiple actors.
                        transform.exploded=vtkSmartPointer<vtkMatrix4x4>::New();
                        if(auto* user=actor->GetUserMatrix()) transform.exploded->DeepCopy(user);
                        actor->SetUserMatrix(transform.exploded);
                    }
                    for(int i=0;i<3;++i) transform.exploded->SetElement(i,3,transform.translation[i]+offset[i]);
                }
            }
        }
        scene->positionMarkers();
        scene->clippingRange();
    }
    if(colorsChanged) {
        for(const auto& [actor,property]:scene->originalProperties) { (void)property; styleActor(actor); }
        scene->highlighted=selected;
    }
    if(moved || fillChanged) applyCaps();
}
void InspectionVtkView::applyCaps(bool geometry) {
    if(!scene) return;
    const bool active=std::any_of(scene->activeCuts.begin(),scene->activeCuts.end(),[](bool value) { return value; }) && scene->display["cap_cuts"].toBool(true);
    if(active && !scene->capsPrepared) { scene->prepareCaps(); geometry=true; }
    scene->capTriangles=0;
    for(auto& cap:scene->caps) {
        const auto offset=scene->offsets.at(cap.id);
        cap.actor->SetPosition(offset[0],offset[1],offset[2]);
        if(active && geometry) {
            std::array<vtkSmartPointer<vtkPlane>,3> planes;
            const auto* bounds=cap.input->GetBounds();
            bool crosses=false, discarded=false;
            for(int i=0;i<3;++i) if(scene->activeCuts[i]) {
                const double position=scene->planes[i]->GetOrigin()[i]-offset[i];
                const double low=bounds[2*i], high=bounds[2*i+1];
                if(position<low || position>high) {
                    // A non-crossing half-space either keeps this entire solid
                    // or prevents every other plane from producing a visible cap.
                    if(scene->planes[i]->GetNormal()[i]>0 ? position>high : position<low) discarded=true;
                    continue;
                }
                crosses=true;
                auto plane=vtkSmartPointer<vtkPlane>::New();
                double origin[3]{}; origin[i]=position;
                plane->SetOrigin(origin); plane->SetNormal(scene->planes[i]->GetNormal()); planes[i]=plane;
            }
            cap.hasFaces=false;
            if(discarded || !crosses) {
                cap.actor->VisibilityOff();
                continue;
            }
            bool failed=false;
            vtkNew<vtkAppendPolyData> faces;
            // Section each plane against the original closed surface, then
            // clip that face by the remaining half-spaces. This avoids
            // retriangulating previously generated caps at plane intersections.
            for(int i=0;i<3;++i) if(planes[i]) {
                vtkNew<vtkCutter> cutter; cutter->SetInputData(cap.input); cutter->SetCutFunction(planes[i]);
                cutter->SetOutputPointsPrecision(vtkAlgorithm::DOUBLE_PRECISION);
                vtkNew<vtkContourTriangulator> triangulator; triangulator->SetInputConnection(cutter->GetOutputPort());
                triangulator->Update();
                if(triangulator->GetTriangulationError()) { failed=true; continue; }
                vtkSmartPointer<vtkPolyData> face=triangulator->GetOutput();
                for(int j=0;j<3;++j) if(j!=i && planes[j]) {
                    vtkNew<vtkClipPolyData> clip; clip->SetInputData(face); clip->SetClipFunction(planes[j]);
                    clip->SetOutputPointsPrecision(vtkAlgorithm::DOUBLE_PRECISION);
                    clip->Update(); face=clip->GetOutput();
                }
                vtkNew<vtkFloatArray> axis;
                axis->SetName("cap_axis");
                axis->SetNumberOfValues(face->GetNumberOfPoints());
                axis->FillValue(float(i));
                face->GetPointData()->AddArray(axis);
                faces->AddInputData(face);
            }
            ++scene->capBuilds;
            if(!failed && faces->GetNumberOfInputConnections(0)) {
                faces->Update(); vtkPolyDataMapper::SafeDownCast(cap.actor->GetMapper())->SetInputData(faces->GetOutput());
                cap.hasFaces=faces->GetOutput()->GetNumberOfCells()>0;
            }
        }
        const bool visible=active && !scene->hidden.contains(cap.id) && cap.hasFaces;
        cap.actor->SetVisibility(visible);
        const QColor color=selected==cap.id?QColor("#ffbf47"):scene->colors.at(cap.id);
        cap.actor->GetProperty()->SetColor(color.redF(),color.greenF(),color.blueF());
        if(visible && cap.actor->GetMapper()->GetInput()) scene->capTriangles+=int(cap.actor->GetMapper()->GetInput()->GetNumberOfCells());
    }
}
void InspectionVtkView::applySelection() {
    if(!scene || scene->highlighted==selected) return;
    const auto prior=scene->actors.find(scene->highlighted);
    if(prior!=scene->actors.end()) for(auto* actor:prior->second) {
        styleActor(actor);
        ++scene->selectionActorUpdates;
    }
    if(const auto found=scene->actors.find(selected);found!=scene->actors.end()) for(auto* actor:found->second) {
        styleActor(actor);
        ++scene->selectionActorUpdates;
    }
    scene->highlighted=selected;
    applyCaps(false);
}
QJsonObject InspectionVtkView::pick(double x,double y,QString& error) {
    if(!scene || !std::isfinite(x) || !std::isfinite(y) || x<0 || y<0 || x>=width() || y>=height()) { error="Pick coordinates must lie on the loaded surface"; return {}; }
    ++picks;
    QuietVtk quiet;
    // Qt is top-left logical pixels. VTK uses bottom-left physical pixels.
    const double ratio=devicePixelRatio();
    const int hit=scene->picker->Pick(x*ratio,(height()-y)*ratio-1,0,scene->renderer);
    selected.clear(); selectedTarget={}; staleSelection.clear();
    if(hit) {
        auto* actor=scene->picker->GetActor();
        if(auto found=scene->actorSources.find(actor);found!=scene->actorSources.end()) {
            selectedTarget=scene->source.nodes[found->second].target;
            selected=selectedTarget["id"].toString();
            QJsonObject anchor{{"kind","surface_point"},{"position_local",triple(scene->picker->GetMapperPosition())},
                {"normal_local",triple(scene->picker->GetMapperNormal())}};
            const auto& sourceActors=scene->importer->nodeActors().at(scene->source.nodes[found->second].index);
            if(scene->clip>=0 && scene->picker->GetCellId()>=0) {
                for(size_t i=0;i<sourceActors.size();++i) if(sourceActors[i]==actor) {
                    anchor["primitive"]=int(i); anchor["cell"]=qint64(scene->picker->GetCellId());
                    anchor["sub_id"]=scene->picker->GetSubId(); anchor["pcoords"]=triple(scene->picker->GetPCoords());
                    break;
                }
            }
            selectedTarget["anchor"]=anchor;
        } else if(auto cap=scene->capTargets.find(actor);cap!=scene->capTargets.end()) {
            selected=scene->pickedCap(cap->second);
            selectedTarget=scene->source.nodes[scene->partIndex.value(selected)].target;
        } else selectedTarget={{"mapped",false},{"name","Source identity unavailable"},{"position_world",triple(scene->picker->GetPickPosition())}};
    }
    applySelection(); update(); changed(); return state();
}
bool InspectionVtkView::applyView(const QJsonObject& view,QString& error) {
    if(!scene) { error="Inspection is not loaded"; return false; }
    for(const auto& binding:{std::pair{"revision",scene->source.revision},std::pair{"dependency_revision",scene->source.dependencyRevision}}) {
        if(view.contains(binding.first) && (!view[binding.first].isString() || view[binding.first].toString()!=binding.second)) {
            error="Inspection view belongs to a different model or dependency revision"; return false;
        }
    }
    if((view.contains("cuts") && !view["cuts"].isArray()) || (view.contains("hidden") && !view["hidden"].isArray()) ||
        (view.contains("camera") && !view["camera"].isObject()) || (view.contains("selection") && !view["selection"].isObject()) ||
        (view.contains("selected") && !targetReference(view["selected"]))) {
        error="Invalid inspection view field type"; return false;
    }
    const auto cuts=view["cuts"].toArray(), hidden=view["hidden"].toArray();
    QSet<QString> hiddenSet;
    QJsonArray normalizedCuts;
    if(!normalizeCuts(cuts,normalizedCuts,error)) return false;
    if(!scene->parseHidden(hidden,hiddenSet,error)) return false;
    const QString nextSelected=targetId(view["selected"]);
    if(!nextSelected.isEmpty() && !scene->actors.contains(nextSelected)) { error="Selected target is unavailable in this model revision"; return false; }
    const auto camera=view["camera"].toObject();
    if(!camera.isEmpty() && !validCamera(camera)) { error="Invalid inspection camera"; return false; }
    if(view.contains("orthographic") && !view["orthographic"].isBool()) { error="Inspection projection must be boolean"; return false; }
    if(view.contains("display") && !validDisplay(view["display"],error)) return false;
    if(view["display"].toObject()["explosion"].toDouble()>0 && scene->unmapped) { error="Part explosion requires complete source identity mapping"; return false; }
    const auto priorSelection=view["selection"].toObject();
    const auto anchor=priorSelection["anchor"].toObject();
    double normalLength=0; for(const auto& value:anchor["normal_local"].toArray()) normalLength+=std::pow(value.toDouble(),2);
    if(priorSelection.contains("anchor") && (!priorSelection["anchor"].isObject() || !boundedVector3(anchor["position_local"]) ||
        !boundedVector3(anchor["normal_local"]) || !std::isfinite(normalLength) || normalLength<1e-18 || anchor["kind"].toString()!="surface_point")) {
        error="Invalid inspection surface anchor"; return false;
    }
    if(anchor.contains("primitive") && (!boundedVector3(anchor["pcoords"]) || anchor["primitive"].toInt(-1)<0 ||
        anchor["cell"].toInteger(-1)<0 || anchor["sub_id"].toInt(-1)<0)) {
        error="Invalid inspection triangle anchor"; return false;
    }
    if(view.contains("animation_pose")) {
        const auto pose=view["animation_pose"].toObject();
        const int clip=pose["clip"].toInt(-1);
        const double seconds=pose["seconds"].toDouble(-1);
        if(!pose["clip"].isDouble() || pose["clip"].toDouble()!=clip || !pose["seconds"].isDouble() ||
            clip<0 || clip>=scene->clips.size() || seconds<0 || !std::isfinite(seconds)) { error="Invalid inspection animation pose"; return false; }
        if(!updatePose(seconds,clip,error)) return false;
        restartPlaybackClock();
    }
    if(view.contains("orthographic")) {
        auto settings=config["settings"].toObject(); settings["orthographic"]=view["orthographic"];
        config["settings"]=settings;
        scene->renderer->GetActiveCamera()->SetParallelProjection(view["orthographic"].toBool());
    }
    scene->cuts=normalizedCuts; scene->hidden=hiddenSet; selected=nextSelected; selectedTarget={};
    if(!selected.isEmpty()) selectedTarget=scene->source.nodes[scene->partIndex.value(selected)].target;
    if(!selected.isEmpty() && priorSelection["id"].toString()==selected && !anchor.isEmpty()) {
        QJsonObject resolved;
        for(const auto* key:{"kind","position_local","normal_local","primitive","cell","sub_id","pcoords"})
            if(anchor.contains(key)) resolved[key]=anchor[key];
        selectedTarget["anchor"]=resolved;
    }
    const auto previousDisplay=scene->display;
    const auto display=view["display"].toObject();
    for(auto it=display.begin();it!=display.end();++it) scene->display[it.key()]=it.value();
    applyDisplay(previousDisplay); applyCuts(); applyVisibility(); if(!camera.isEmpty()) restoreCamera(camera);
    return true;
}
QJsonObject InspectionVtkView::inspect(const QJsonObject& request,QString& error) {
    const QString action=request["action"].toString("state");
    if(action=="state") return state();
    if(!scene) { error="Inspection is not loaded"; return {}; }
    if(action=="parts") {
        const int offset=request["offset"].toInt(0),limit=request["limit"].toInt(100);
        if(offset<0 || limit<1 || limit>100) { error="Parts require offset >= 0 and limit 1 to 100"; return {}; }
        QJsonArray items; qsizetype bytes=0;
        for(int i=offset;i<std::min(qint64(offset)+limit,qint64(scene->parts.size()));++i) {
            auto target=scene->source.nodes[scene->parts[i]].target;
            if(scene->colors.contains(target["id"].toString())) target["display_color"]=scene->colors.at(target["id"].toString()).name();
            const auto size=QJsonDocument(target).toJson(QJsonDocument::Compact).size();
            if(bytes+size>240*1024) break;
            items.append(target); bytes+=size;
        }
        return {{"items",items},{"total",int(scene->parts.size())},{"offset",offset},{"has_more",offset+items.size()<qsizetype(scene->parts.size())},{"revision",scene->source.revision}};
    }
    if(action=="pick") return pick(request["x"].toDouble(-1),request["y"].toDouble(-1),error);
    if(action=="apply") {
        if(!request["view"].isObject() || (request.contains("record_undo") && !request["record_undo"].isBool())) { error="Apply requires an inspection view object and boolean record_undo"; return {}; }
        const auto prior=scene->hidden;
        if(!applyView(request["view"].toObject(),error)) return {};
        if(request["record_undo"].toBool(true)) scene->rememberHidden(prior);
    } else if(action=="commit_hidden") {
        if(!request["hidden"].isArray()) { error="Visibility undo requires a hidden target array"; return {}; }
        QSet<QString> prior;
        if(!scene->parseHidden(request["hidden"].toArray(),prior,error)) return {};
        scene->rememberHidden(std::move(prior));
        return state();
    } else if(action=="display") {
        if(!validDisplay(request["display"],error)) return {};
        const auto display=request["display"].toObject();
        if(display["explosion"].toDouble()>0 && scene->unmapped) { error="Part explosion requires complete source identity mapping"; return {}; }
        const auto previousDisplay=scene->display;
        for(auto it=display.begin();it!=display.end();++it) scene->display[it.key()]=it.value();
        applyDisplay(previousDisplay);
    } else if(action=="select") {
        const QString id=targetId(request["target"]);
        if(!id.isEmpty() && !scene->actors.contains(id)) { error="Target identity is unavailable in this model revision"; return {}; }
        selected=id; selectedTarget={}; staleSelection.clear();
        if(!id.isEmpty()) selectedTarget=scene->source.nodes[scene->partIndex.value(id)].target;
        applySelection();
    } else if(action=="hide" || action=="show" || action=="isolate") {
        const QString id=request.contains("target")?targetId(request["target"]):selected;
        if(!scene->actors.contains(id)) { error="Select an available component first"; return {}; }
        if(action=="isolate" && scene->unmapped>0) { error="Isolate requires complete source identity mapping"; return {}; }
        auto nextHidden=scene->hidden;
        if(action=="hide") nextHidden.insert(id);
        else if(action=="show") nextHidden.remove(id);
        else { nextHidden.clear(); for(const auto& [other,actors]:scene->actors) { (void)actors; if(other!=id) nextHidden.insert(other); } }
        if(!boundedHidden(nextHidden)) { error="Hidden target state exceeds 128 KiB"; return {}; }
        scene->rememberHidden(scene->hidden);
        scene->hidden=std::move(nextHidden);
        applyVisibility();
    } else if(action=="restore") {
        if(request["all"].toBool()) { scene->hidden.clear(); scene->undo.clear(); }
        else if(request["last"].toBool() && !scene->undo.empty()) { scene->hidden=scene->undo.back(); scene->undo.pop_back(); }
        else if(!request["last"].toBool()) { error="Restore requires all:true or last:true"; return {}; }
        applyVisibility();
    } else if(action=="cut") {
        if((request.contains("enabled") && !request["enabled"].isBool()) || (request.contains("keep") && !request["keep"].isString())) {
            error="Clipping enabled must be boolean and keep must be a string"; return {};
        }
        QJsonArray cuts; const auto axis=request["axis"].toString();
        for(const auto& cut:scene->cuts) if(cut.toObject()["axis"].toString()!=axis) cuts.append(cut);
        cuts.append(QJsonObject{{"axis",axis},{"position",request["position"]},{"keep",request["keep"].toString("positive")},{"enabled",request["enabled"].toBool(true)}});
        QJsonArray normalized;
        if(!normalizeCuts(cuts,normalized,error)) return {};
        scene->cuts=normalized; applyCuts();
    } else if(action=="markers") {
        const auto items=request["items"].toArray();
        if(items.size()>200) { error="At most 200 viewport markers are supported"; return {}; }
        std::vector<Scene::MarkerTarget> anchors;
        for(const auto& value:items) {
          const auto targets=value.toObject()["targets"].toArray();
          if(targets.size()>16) { error="Each viewport marker may refer to at most 16 targets"; return {}; }
          for(const auto& target:targets) {
            const auto t=target.toObject(),anchor=t["anchor"].toObject();
            if(!vector3(anchor["position_local"])) continue;
            auto node=scene->partIndex.constFind(t["id"].toString());
            if(node!=scene->partIndex.cend()) anchors.push_back({node.value(),anchor});
            if(anchors.size()>200) { error="At most 200 viewport pin anchors are supported"; return {}; }
          }
        }
        for(auto& marker:scene->markers) scene->renderer->RemoveActor(marker);
        scene->markers.clear(); scene->markerPositions.clear();
        double extent=0; for(int i=0;i<3;++i) extent=std::max(extent,scene->bounds[i*2+1]-scene->bounds[i*2]);
        vtkNew<vtkSphereSource> sphere; sphere->SetRadius(std::max(extent*.006,1e-5)); sphere->SetThetaResolution(10); sphere->SetPhiResolution(8); sphere->Update();
        vtkNew<vtkPolyDataMapper> mapper; mapper->SetInputData(sphere->GetOutput());
        for(const auto& target:anchors) {
            vtkNew<vtkActor> actor; actor->SetMapper(mapper); actor->PickableOff(); actor->UseBoundsOff();
            scene->markerPositions[actor]=target;
            actor->GetProperty()->SetColor(1,.65,.15); actor->GetProperty()->SetAmbient(1); actor->GetProperty()->SetDiffuse(0);
            scene->renderer->AddActor(actor); scene->markers.push_back(actor);
        }
        scene->positionMarkers();
    } else { error="Unknown inspection action"; return {}; }
    update();
    if(action!="markers") changed();
    return state();
}
void InspectionVtkView::wheelEvent(QWheelEvent* e) {
    if(scene) {
        auto* c=scene->renderer->GetActiveCamera(); const double factor=std::pow(1.0015,e->angleDelta().y());
        if(c->GetParallelProjection()) c->SetParallelScale(c->GetParallelScale()/factor); else c->Dolly(factor);
        scene->clippingRange(); update(); rememberCamera();
    }
    e->accept();
}
void InspectionVtkView::mousePressEvent(QMouseEvent* e) {
    pressed=last=e->position(); dragged=false; doubleClick=false;
    if(activated) activated();
    requestActivate(); e->accept();
}
void InspectionVtkView::mouseMoveEvent(QMouseEvent* e) {
    if(!scene || e->buttons()==Qt::NoButton) { last=e->position(); return; }
    if(!dragged && (e->position()-pressed).manhattanLength()<QApplication::startDragDistance()) return;
    dragged=true;
    const auto delta=e->position()-last; last=e->position(); auto* c=scene->renderer->GetActiveCamera();
    if(e->buttons().testFlag(Qt::MiddleButton) || e->buttons().testFlag(Qt::RightButton) || e->modifiers().testFlag(Qt::ShiftModifier)) {
        const auto* p=c->GetPosition(); const auto* f=c->GetFocalPoint();
        scene->renderer->SetWorldPoint(f[0],f[1],f[2],1); scene->renderer->WorldToDisplay(); const double depth=scene->renderer->GetDisplayPoint()[2];
        scene->renderer->SetDisplayPoint(0,0,depth); scene->renderer->DisplayToWorld();
        double origin[4]; scene->renderer->GetWorldPoint(origin);
        scene->renderer->SetDisplayPoint(delta.x()*devicePixelRatio(),-delta.y()*devicePixelRatio(),depth); scene->renderer->DisplayToWorld();
        double moved[4]; scene->renderer->GetWorldPoint(moved); double shift[3];
        for(int i=0;i<3;++i) shift[i]=origin[i]/origin[3]-moved[i]/moved[3];
        c->SetPosition(p[0]+shift[0],p[1]+shift[1],p[2]+shift[2]); c->SetFocalPoint(f[0]+shift[0],f[1]+shift[1],f[2]+shift[2]);
    } else if(config["settings"].toObject()["lock_horizon"].toBool(true)) orbit(-delta.x()*.4*std::numbers::pi/180,delta.y()*.4*std::numbers::pi/180);
    else { c->Azimuth(-delta.x()*.4); c->Elevation(delta.y()*.4); c->OrthogonalizeViewUp(); }
    scene->clippingRange(); update(); rememberCamera(false); e->accept();
}
void InspectionVtkView::mouseReleaseEvent(QMouseEvent* e) {
    if(scene && !dragged && !doubleClick && e->button()==Qt::LeftButton && e->modifiers()==Qt::NoModifier) {
        QString ignored; pick(e->position().x(),e->position().y(),ignored);
    } else if(dragged) rememberCamera();
    e->accept();
}
void InspectionVtkView::mouseDoubleClickEvent(QMouseEvent* e) { doubleClick=true; fit(); e->accept(); }

extern "C" Q_DECL_EXPORT ModelHandle asset_preview_create_inspection(QJsonObject config,QWidget* parent,LoadedCallback loaded,InspectionCallback changed,InspectionEventCallback event) {
    auto* view=new InspectionVtkView(std::move(config));
    view->loaded=std::move(loaded); view->inspectionChanged=std::move(changed); view->inspectionEvent=std::move(event);
    auto* surface=QWidget::createWindowContainer(view,parent); surface->setFocusPolicy(Qt::StrongFocus);
    return {surface,view};
}
