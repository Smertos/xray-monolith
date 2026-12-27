add_library(xrCDB STATIC
    Frustum.cpp
    ISpatial.cpp
    ISpatial_q_box.cpp
    ISpatial_q_frustum.cpp
    ISpatial_q_ray.cpp
    ISpatial_verify.cpp
    Opcode.cpp
    OPC_AABB.cpp
    OPC_AABBCollider.cpp
    OPC_AABBTree.cpp
    OPC_Collider.cpp
    OPC_Common.cpp
    OPC_Container.cpp
    OPC_Matrix3x3.cpp
    OPC_Matrix4x4.cpp
    OPC_Model.cpp
    OPC_OBB.cpp
    OPC_OBBCollider.cpp
    OPC_OptimizedTree.cpp
    OPC_Plane.cpp
    OPC_PlanesCollider.cpp
    OPC_Point.cpp
    OPC_Ray.cpp
    OPC_RayCollider.cpp
    OPC_SphereCollider.cpp
    OPC_TreeBuilders.cpp
    OPC_TreeCollider.cpp
    OPC_Triangle.cpp
    OPC_VolumeCollider.cpp
    StdAfx.cpp
    xrCDB.cpp
    xrCDB_box.cpp
    xrCDB_Collector.cpp
    xrCDB_frustum.cpp
    xrCDB_ray.cpp
    xrXRC.cpp
    xr_area.cpp
    xr_area_query.cpp
    xr_area_raypick.cpp
)

xray_apply_target_defaults(xrCDB)
xray_target_windows_library_definitions(xrCDB XRCDB_EXPORTS TRUE)
xray_target_pch(xrCDB "${CMAKE_CURRENT_SOURCE_DIR}/StdAfx.h" "${CMAKE_CURRENT_SOURCE_DIR}/StdAfx.cpp")

target_include_directories(xrCDB
    PUBLIC
        "${CMAKE_CURRENT_SOURCE_DIR}"
        "${XRAY_SOURCE_DIR}/xrCore"
)

target_link_libraries(xrCDB
    PUBLIC
        xrAPI
        xrCore
)

xray_target_unity(xrCDB 0 PREFIX_HEADER "${CMAKE_CURRENT_SOURCE_DIR}/StdAfx.h" SKIP xrCDB_ray.cpp)
xray_target_core_pch(xrCDB)
