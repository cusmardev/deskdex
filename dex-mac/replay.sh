#!/bin/sh
# Replays the animation of the last catch (ball flying in + card), without adding anything to the dex.
swift - <<'SW'
import Foundation
DistributedNotificationCenter.default().postNotificationName(NSNotification.Name("local.creature-hunt.dex.replay"), object: nil, userInfo: nil, deliverImmediately: true)
SW
