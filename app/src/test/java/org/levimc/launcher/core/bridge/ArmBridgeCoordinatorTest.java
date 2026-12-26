package org.levimc.launcher.core.bridge;

import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertFalse;
import static org.junit.Assert.assertTrue;

import org.junit.Test;

public class ArmBridgeCoordinatorTest {

    @Test
    public void loadsEverythingInProcessOn64BitHost() {
        assertEquals(ArmBridgeCoordinator.Decision.IN_PROCESS,
                ArmBridgeCoordinator.decide(NativeModAbi.ABI_ARM64, true, false));
        assertEquals(ArmBridgeCoordinator.Decision.IN_PROCESS,
                ArmBridgeCoordinator.decide(NativeModAbi.ABI_ARM32, true, false));
        assertFalse(ArmBridgeCoordinator.needsArm64Bridge(NativeModAbi.ABI_ARM64, true));
    }

    @Test
    public void keepsArm32ModsInProcessOn32BitHost() {
        assertEquals(ArmBridgeCoordinator.Decision.IN_PROCESS,
                ArmBridgeCoordinator.decide(NativeModAbi.ABI_ARM32, false, false));
        assertEquals(ArmBridgeCoordinator.Decision.IN_PROCESS,
                ArmBridgeCoordinator.decide(NativeModAbi.ABI_ARM32, false, true));
        assertFalse(ArmBridgeCoordinator.needsArm64Bridge(NativeModAbi.ABI_ARM32, false));
    }

    @Test
    public void keepsUnclassifiedModsInProcessOn32BitHost() {
        assertEquals(ArmBridgeCoordinator.Decision.IN_PROCESS,
                ArmBridgeCoordinator.decide(NativeModAbi.ABI_INVALID, false, true));
        assertEquals(ArmBridgeCoordinator.Decision.IN_PROCESS,
                ArmBridgeCoordinator.decide(NativeModAbi.ABI_OTHER, false, true));
    }

    @Test
    public void routesArm64ModsToBridgeOnlyWhenHostIsAvailable() {
        assertTrue(ArmBridgeCoordinator.needsArm64Bridge(NativeModAbi.ABI_ARM64, false));
        assertEquals(ArmBridgeCoordinator.Decision.ARM64_BRIDGE,
                ArmBridgeCoordinator.decide(NativeModAbi.ABI_ARM64, false, true));
        assertEquals(ArmBridgeCoordinator.Decision.UNSUPPORTED,
                ArmBridgeCoordinator.decide(NativeModAbi.ABI_ARM64, false, false));
    }
}
