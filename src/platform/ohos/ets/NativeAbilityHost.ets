import { AbilityConstant, common, Configuration, Want } from '@kit.AbilityKit';
import { window } from '@kit.ArkUI';

// Companion to ohos_runtime.h and ohos_application.h. Forward the owning
// UIAbility's lifecycle, Want, configuration, memory-level, and WindowStage
// callbacks on its ArkTS UI thread so all NativeAPI modules (Application,
// NotificationManager, ProtocolHandler, etc.) share one unified host seam.
export type NativeAbilityLifecycleName = 'create' | 'foreground' | 'background' | 'destroy';

export interface NativeAbilityBridge {
  attachContext(context: common.UIAbilityContext): boolean;
  applicationLifecycle(context: common.UIAbilityContext, event: NativeAbilityLifecycleName): boolean;
  handleAbilityWant(want: Want, isLaunch: boolean): boolean;
  handleConfigurationUpdate(newConfig: Configuration): void;
  handleMemoryLevel(level: AbilityConstant.MemoryLevel): void;
  attachWindowStage?(stage: window.WindowStage): boolean;
}

export class NativeAbilityHost {
  private bridge: NativeAbilityBridge;
  private context?: common.UIAbilityContext;

  constructor(bridge: NativeAbilityBridge) {
    this.bridge = bridge;
  }

  onCreate(context: common.UIAbilityContext, want: Want): boolean {
    this.context = context;
    if (!this.bridge.attachContext(context)) {
      return false;
    }
    this.bridge.applicationLifecycle(context, 'create');
    return this.bridge.handleAbilityWant(want, true);
  }

  onNewWant(want: Want): boolean {
    return this.bridge.handleAbilityWant(want, false);
  }

  onWindowStageCreate(stage: window.WindowStage): boolean {
    if (!this.bridge.attachWindowStage) {
      return false;
    }
    return this.bridge.attachWindowStage(stage);
  }

  onForeground(): void {
    if (this.context) {
      this.bridge.applicationLifecycle(this.context, 'foreground');
    }
  }

  onBackground(): void {
    if (this.context) {
      this.bridge.applicationLifecycle(this.context, 'background');
    }
  }

  onConfigurationUpdate(newConfig: Configuration): void {
    this.bridge.handleConfigurationUpdate(newConfig);
  }

  onMemoryLevel(level: AbilityConstant.MemoryLevel): void {
    this.bridge.handleMemoryLevel(level);
  }

  onDestroy(): void {
    if (this.context) {
      const ctx = this.context;
      this.context = undefined;
      this.bridge.applicationLifecycle(ctx, 'destroy');
    }
  }
}
