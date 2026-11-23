#ifndef UNIT_ID_H_
#define UNIT_ID_H_

#include <stddef.h>

// The unit's id: four hex characters from the end of its MAC, in every name it goes by (om-<id> on the network,
// PROV_<id> while it is set up)
#define UNIT_ID_SIZE 5

/**
 * The id, read from eFuse (no Wi-Fi needed).
 *
 * @param out UNIT_ID_SIZE.
 */
void unit_id(char *out);

#endif  // UNIT_ID_H_
