#ifndef MACCONTROLD_SESSION_TOPOLOGY_VARIANT_H
#define MACCONTROLD_SESSION_TOPOLOGY_VARIANT_H

#include "topology.h"

#define MC_TOPOLOGY_MAX_RESPONSE_BYTES (1024U * 1024U)

GVariant *mc_topology_to_variant(const McTopologyInput *topology,
                                 GError **error);

#endif
