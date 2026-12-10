#pragma once

#include "vtk_asset.h"
#include <QImage>
#include <QJsonArray>
#include <QJsonObject>
#include <QPainter>
#include <vtkCellArray.h>
#include <vtkImageData.h>
#include <algorithm>
#include <cmath>

namespace inspection {
inline constexpr int PartRasterLimit=512;

// Descriptors retain only references into the imported scene. A PiP requests
// the one bounded raster it displays, using the existing decoded pixels.
struct PartImage {
    QJsonObject description;
    vtkImageData* image=nullptr;
    vtkPolyData* mesh=nullptr;
    vtkDataArray* uv=nullptr;
    int channel=-1;
};
struct PartImages {
    std::vector<PartImage> pages;
    qint64 triangles=0;
    int maps=0, uvSets=0;
};

inline PartImages describePart(const Gltf::Model& asset,int nodeIndex) {
    PartImages result;
    const int meshIndex=asset.Nodes.at(size_t(nodeIndex)).Mesh;
    const auto& primitives=asset.Meshes.at(size_t(meshIndex)).Primitives;
    constexpr size_t maxPages=256;
    for(size_t index=0;index<primitives.size();++index) {
        const auto& primitive=primitives[index];
        auto* geometry=primitive.Geometry.GetPointer();
        result.triangles+=geometry->GetNumberOfPolys();
        auto* strips=geometry->GetStrips();
        if(strips->GetNumberOfCells()) result.triangles+=strips->GetNumberOfConnectivityIds()-2*strips->GetNumberOfCells();
        const auto source=QString("Primitive %1").arg(index+1);
        auto* attributes=geometry->GetPointData();
        for(int i=0;i<attributes->GetNumberOfArrays();++i) {
            auto* uv=attributes->GetArray(i);
            if(!uv || !uv->GetName() || uv->GetNumberOfComponents()!=2) continue;
            const QString name=QString::fromLatin1(uv->GetName());
            if(!name.startsWith("TEXCOORD_")) continue;
            ++result.uvSets;
            if(result.pages.size()<maxPages) result.pages.push_back({{{"label",QString("UV %1").arg(name.mid(9))},
                {"detail",source},{"kind","uv"}},nullptr,geometry,uv});
        }
        if(primitive.Material<0 || size_t(primitive.Material)>=asset.Materials.size()) continue;
        const auto& material=asset.Materials[primitive.Material];
        const auto add=[&](const char* label,const Gltf::TextureInfo& tex,int channel=-1) {
            if(tex.Index<0 || size_t(tex.Index)>=asset.Textures.size()) return;
            const int imageIndex=asset.Textures[tex.Index].Source;
            if(imageIndex<0 || size_t(imageIndex)>=asset.Images.size()) return;
            const auto& binding=asset.Images[imageIndex];
            auto* image=binding.ImageData.GetPointer();
            if(!image) return;
            ++result.maps;
            if(result.pages.size()>=maxPages) return;
            const auto* size=image->GetDimensions();
            const auto detail=QString("%1 × %2 · UV %3").arg(size[0]).arg(size[1]).arg(tex.TexCoord);
            const auto name=QString::fromStdString(binding.Name).left(128);
            const auto materialName=QString::fromStdString(material.Name).left(128);
            result.pages.push_back({{{"label",label},{"detail",detail},{"kind","map"},
                {"image",name},{"material",materialName},{"primitive",source},{"width",size[0]},{"height",size[1]}},image,nullptr,nullptr,channel});
        };
        add("Base color",material.PbrMetallicRoughness.BaseColorTexture);
        add("Normal",material.NormalTexture);
        add("Roughness",material.PbrMetallicRoughness.MetallicRoughnessTexture,1);
        add("Metallic",material.PbrMetallicRoughness.MetallicRoughnessTexture,2);
        add("Occlusion",material.OcclusionTexture,0);
        add("Emissive",material.EmissiveTexture);
    }
    return result;
}

inline QImage textureThumbnail(vtkImageData* data,int channel) {
    const auto* size=data->GetDimensions();
    const auto* extent=data->GetExtent();
    auto* scalars=data->GetPointData()->GetScalars();
    if(!scalars || size[0]<=0 || size[1]<=0 || (channel>=0 && scalars->GetNumberOfComponents()<=channel)) return {};
    const QSize original(size[0],size[1]);
    const auto bound=std::max(size[0],size[1])<=PartRasterLimit?original:
        original.scaled(PartRasterLimit,PartRasterLimit,Qt::KeepAspectRatio).expandedTo({1,1});
    QImage raster(bound,QImage::Format_ARGB32);
    const int components=scalars->GetNumberOfComponents();
    const double multiplier=scalars->GetDataType()==VTK_UNSIGNED_SHORT?255.0/65535:1;
    for(int y=0;y<bound.height();++y) {
        auto* line=reinterpret_cast<QRgb*>(raster.scanLine(y));
        for(int x=0;x<bound.width();++x) {
            int texel[]{extent[0]+int(qint64(x)*size[0]/bound.width()),extent[3]-int(qint64(y)*size[1]/bound.height()),extent[4]};
            const auto index=data->ComputePointId(texel);
            auto get=[&](int i) { return int(std::clamp(scalars->GetComponent(index,i)*multiplier,0.0,255.0)); };
            const int r=get(std::max(0,channel));
            const bool rgb=channel<0 && components>=3;
            const int alpha=channel>=0?255:components==4?get(3):components==2?get(1):255;
            line[x]=qRgba(r,rgb?get(1):r,rgb?get(2):r,alpha);
        }
    }
    return raster;
}

inline QImage uvThumbnail(vtkPolyData* mesh,vtkDataArray* uv) {
    QImage raster(PartRasterLimit,PartRasterLimit,QImage::Format_RGB32);
    raster.fill(QColor("#202428"));
    QPainter painter(&raster);
    const auto* u=uv->GetRange(0);
    const double minU=std::min(0.0,u[0]), maxU=std::max(1.0,u[1]);
    const auto* v=uv->GetRange(1);
    const double minV=std::min(0.0,v[0]), maxV=std::max(1.0,v[1]);
    const double scale=(PartRasterLimit-32)/std::max(maxU-minU,maxV-minV);
    const auto project=[&](double x,double y) {
        return QPointF(PartRasterLimit*.5+(x-(minU+maxU)*.5)*scale,PartRasterLimit*.5+(y-(minV+maxV)*.5)*scale);
    };
    painter.setPen(QPen(QColor("#555d65"),2)); painter.drawRect(QRectF(project(0,0),project(1,1)));
    painter.setPen(QPen(QColor("#b9d1e4"),2));
    const auto edge=[&](vtkIdType a,vtkIdType b) {
        const auto first=project(uv->GetComponent(a,0),uv->GetComponent(a,1));
        const auto second=project(uv->GetComponent(b,0),uv->GetComponent(b,1));
        if(std::isfinite(first.x()) && std::isfinite(first.y()) && std::isfinite(second.x()) && std::isfinite(second.y())) painter.drawLine(first,second);
    };
    auto* polygons=mesh->GetPolys();
    const auto stride=std::max<vtkIdType>(1,polygons->GetNumberOfCells()/150000);
    for(vtkIdType cell=0;cell<polygons->GetNumberOfCells();cell+=stride) {
        vtkIdType n=0;
        const vtkIdType* ids=nullptr;
        polygons->GetCellAtId(cell,n,ids);
        for(vtkIdType i=0;i<n;++i) edge(ids[i],ids[(i+1)%n]);
    }
    auto* strips=mesh->GetStrips();
    for(vtkIdType cell=0;cell<strips->GetNumberOfCells();++cell) {
        vtkIdType n=0;
        const vtkIdType* ids=nullptr;
        strips->GetCellAtId(cell,n,ids);
        const auto stride=std::max<vtkIdType>(1,n/150000);
        for(vtkIdType i=2;i<n;i+=stride) {
            edge(ids[i-2],ids[i-1]); edge(ids[i-1],ids[i]); edge(ids[i],ids[i-2]);
        }
    }
    painter.end();
    return raster;
}
}
