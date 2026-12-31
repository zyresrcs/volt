# L4D2 `server.dll` — superficie VScript completa (IDA, build 0x982000 / 0x6AFCCCA0)

Generado con IDA (Hex-Rays) recorriendo los 22 llamadores del helper `sub_10038C70` (RVA 0x38C70). Columnas: nombre expuesto, nombre interno, **RVA de la nativa C++** (`[10]` de la entrada, relativo a la base de `server.dll`; algunas son thunks a un worker común), RVA del thunk de binding (`[9]`) y la ayuda de Valve cuando existe.
Solo aplica si eres el host (listen server `-insecure`): `server.dll` no existe en tu proceso conectado a un servidor remoto. Nada de esto está probado en vivo; las convenciones de llamada (thiscall/stdcall) hay que confirmarlas antes de cablear una función.

Entrada = 48 bytes: `[0]` nombre script, `[1]` nombre interno, `[2]` ayuda, `[3]` tipo de retorno (código), `[9]` thunk, `[10]` nativa, `[11]` flags.


## CBaseAnimating  (registro @ RVA 0x38ec0, 24 entradas)

| Función | Interno | Nativa RVA | Thunk RVA | Ayuda |
|---|---|---|---|---|
| `LookupAttachment` | `LookupAttachment` | `0x324a0` | `0x35c60` | Get the named attachement id |
| `GetAttachmentBone` | `GetAttachmentBone` | `0x32700` | `0x35cc0` | Get the named attachement's parent bone index |
| `GetBoneOrigin` | `ScriptGetBoneOrigin` | `0x34630` | `0x35d30` | Get the bone id's origin vector |
| `GetBoneAngles` | `ScriptGetBoneAngles` | `0x346e0` | `0x35da0` | Get the bone id's angles as a p,y,r vector |
| `LookupActivity` | `LookupActivity` | `0x31800` | `0x35c60` | Get the named activity index |
| `LookupBone` | `LookupBone` | `0x31f40` | `0x35c60` | Get the named bone index |
| `LookupSequence` | `LookupSequence` | `0x31850` | `0x35c60` | Looks up a sequence by sequence name or activity name |
| `SetSequence` | `SetSequence` | `0x36ab0` | `0x31390` | Set a sequence by id |
| `ResetSequence` | `ResetSequence` | `0x38ba0` | `0x31390` | Reset a sequence by id. If the id is different than the current sequence, switch to the new sequence |
| `GetSequence` | `GetSequence` | `0x2e5a0` | `0x35e10` | Get the current sequence id |
| `GetSequenceActivityName` | `GetSequenceActivityName` | `0x31ae0` | `0x35e70` | Get the activity name for a sequence by id |
| `GetSequenceName` | `GetSequenceName` | `0x31a80` | `0x35e70` | Get a sequence name by id |
| `GetSequenceDuration` | `ScriptGetSequenceDuration` | `0x34c60` | `0x35ee0` | Get a sequence duration by id |
| `GetAttachmentOrigin` | `ScriptGetAttachmentOrigin` | `0x30760` | `0x35d30` | Get the attachement id's origin vector |
| `GetAttachmentAngles` | `ScriptGetAttachmentAngles` | `0x30810` | `0x35da0` | Get the attachement id's angles as a p,y,r vector |
| `IsSequenceFinished` | `IsSequenceFinished` | `0x308e0` | `0x35f50` | Ask whether the main sequence is done playing |
| `SetBodygroup` | `SetBodygroup` | `0x371c0` | `0x313d0` | Sets a bodygroup |
| `GetBodygroup` | `GetBodygroup` | `0x32a60` | `0x35cc0` | Get a bodygroup by id |
| `GetBodygroupName` | `GetBodygroupName` | `0x32ab0` | `0x35e70` | Get the bodygroup id's name |
| `FindBodygroupByName` | `FindBodygroupByName` | `0x32b50` | `0x35c60` | Find a bodygroup id by name |
| `GetBodygroupPartName` | `GetBodygroupPartName` | `0x32b00` | `0x35fb0` | Get name by group and part |
| `GetModelScale` | `GetModelScale` | `0x31380` | `0x36030` |  |
| `SetModelScale` | `SetModelScale` | `0x37310` | `0x31420` | (scale, change_duration) Changes a model's scale over time |
| `SetPoseParameter` | `ScriptSetPoseParameter` | `0x35560` | `0x36090` | (id, value) Sets a pose parameter value |

## CBaseCombatCharacter  (registro @ RVA 0x46230, 1 entradas)

| Función | Interno | Nativa RVA | Thunk RVA | Ayuda |
|---|---|---|---|---|
| `GetLastKnownArea` | `ScriptGetLastKnownArea` | `0x3d000` | `0x43110` | Return the last nav area occupied - NULL if unknown |

## CBaseEntity  (registro @ RVA 0x6c3c0, 54 entradas)

| Función | Interno | Nativa RVA | Thunk RVA | Ayuda |
|---|---|---|---|---|
| `ConnectOutput` | `ConnectOutputToScript` | `0x51b10` | `0x54b20` | Adds an I/O connection that will call the named function when the specified output fires |
| `DisconnectOutput` | `DisconnectOutputFromScript` | `0x51c10` | `0x54b20` | Removes a connected script function from an I/O event. |
| `GetHealth` | `GetHealth` | `` | `0x5f320` |  |
| `SetHealth` | `SetHealth` | `0x5ab60` | `0x54b50` |  |
| `GetMaxHealth` | `GetMaxHealth` | `0x52780` | `0x5f320` |  |
| `SetMaxHealth` | `SetMaxHealth` | `0x5ab20` | `0x54b50` |  |
| `TakeDamage` | `ScriptTakeDamage` | `0x59bc0` | `0x54b90` | (flDamage, nDamageType, hAttacker) |
| `TakeDamageEx` | `ScriptTakeDamageEx` | `0x59c30` | `0x54bf0` | (hInflictor, hAttacker, hWeapon, vecDamageForce, vecDamagePosition, flDamage, nDamageType) |
| `GetModelName` | `ScriptGetModelName` | `0x52770` | `0x5f380` |  |
| `SetModel` | `SetModel` | `0x52750` | `0x54cb0` | Set a model for this entity |
| `IsPlayer` | `IsPlayer` | `0x52760` | `0x5f3e0` |  |
| `GetEntityIndex` | `entindex` | `0x253a0` | `0x5f320` |  |
| `PrecacheModel` | `ScriptPrecacheModel` | `0x6c020` | `0x5f440` |  |
| `PrecacheScriptSound` | `Script_PrecacheScriptSound` | `0x1d3da0` | `0x54cb0` |  |
| `Kill` | `ScriptInputKill` | `0x5a170` | `0x54ce0` |  |
| `GetClassname` | `GetClassname` | `0x2a9c0` | `0x5f380` |  |
| `GetName` | `GetEntityNameAsCStr` | `0x52270` | `0x5f380` |  |
| `GetPreTemplateName` | `GetPreTemplateName` | `0x52280` | `0x5f380` | Get the entity name stripped of template unique decoration |
| `GetEntityHandle` | `ScriptGetEHandle` | `0x57cb0` | `0x5f4a0` | Get the entity as an EHANDLE |
| `GetOrigin` | `GetAbsOrigin` | `0x28d20` | `0x5f500` |  |
| `SetOrigin` | `ScriptSetOrigin` | `0x521b0` | `0x54d10` |  |
| `GetForwardVector` | `ScriptGetForward` | `0x52210` | `0x5f500` | Get the forward vector of the entity |
| `SetForwardVector` | `ScriptSetForward` | `0x521d0` | `0x54d10` | Set the orientation of the entity to have this forward vector |
| `GetCenter` | `ScriptGetWorldSpaceCenter` | `0x52240` | `0x5f560` | Get world space center of object - absolute coords |
| `GetVelocity` | `GetAbsVelocity` | `0x2e460` | `0x5f500` |  |
| `SetVelocity` | `SetAbsVelocity` | `0x5e570` | `0x54d10` |  |
| `GetLocalVelocity` | `GetLocalVelocity` | `0x54a00` | `0x5f500` | Get Entity relative velocity |
| `GetBaseVelocity` | `GetBaseVelocity` | `0x54a10` | `0x5f500` | Get Base? velocity |
| `GetLocalAngularVelocity` | `GetLocalAngularVelocity` | `0x308d0` | `0x5f5c0` | Maybe local angvel |
| `ApplyAbsVelocityImpulse` | `ApplyAbsVelocityImpulse` | `0x6f2b0` | `0x54d10` | Apply a Velocity Impulse |
| `ApplyLocalAngularVelocityImpulse` | `ApplyLocalAngularVelocityImpulse` | `0x6f3b0` | `0x54d10` | Apply an Ang Velocity Impulse |
| `SetFriction` | `SetFriction` | `0x5a970` | `0x54d40` | Set PLAYER friction, ignored for objects |
| `SetGravity` | `SetGravity` | `0x4ae30` | `0x54d40` | Set PLAYER gravity, ignored for objects |
| `OverrideFriction` | `OverrideFriction` | `0x5f100` | `0x54d90` | Takes duration, value for a temporary override |
| `GetAngles` | `GetAbsAngles` | `0x30890` | `0x5f5c0` |  |
| `SetAngles` | `SetAbsAngles` | `0x63870` | `0x54e00` |  |
| `GetLocalOrigin` | `GetLocalOrigin` | `0x314d0` | `0x5f500` |  |
| `GetLocalAngles` | `GetLocalAngles` | `0x314e0` | `0x5f5c0` |  |
| `SetLocalOrigin` | `SetLocalOrigin` | `0x63b30` | `0x54d10` |  |
| `SetLocalAngles` | `SetLocalAngles` | `0x63c90` | `0x54e00` |  |
| `SetContext` | `AddContextForScript` | `0x61890` | `0x54e30` | SetContext( name , value, duration ): store any key/value pair in this entity's dialog contexts. Value must be a string. Will last for duration (set -1 to mean 'forever'). |
| `SetContextNum` | `AddContextForScriptNumeric` | `0x618d0` | `0x54e80` | SetContext( name , value, duration ): store any key/value pair in this entity's dialog contexts. Value must be a number (int or float). Will last for duration (set -1 to mean 'forever'). |
| `GetContext` | `GetContextForScript` | `0x5e870` | `0x62d30` | GetContext( name ): looks up a context and returns it if available. May return string, float, or null (if the context isn't found) |
| `GetMoveParent` | `ScriptGetMoveParent` | `0x57360` | `0x5f620` | If in hierarchy, retrieves the entity's parent |
| `GetRootMoveParent` | `ScriptGetRootMoveParent` | `0x573a0` | `0x5f620` | If in hierarchy, walks up the hierarchy to find the root parent |
| `FirstMoveChild` | `ScriptFirstMoveChild` | `0x573c0` | `0x5f620` |  |
| `NextMovePeer` | `ScriptNextMovePeer` | `0x57400` | `0x5f620` |  |
| `GetOwnerEntity` | `ScriptGetOwnerEntity` | `0x57440` | `0x5f620` | Get the owner entity, if there is one |
| `__KeyValueFromString` | `KeyValueFromString` | `0x52050` | `0x5f680` | @ |
| `__KeyValueFromInt` | `KeyValueFromInt` | `0x52060` | `0x5f6e0` | @ |
| `__KeyValueFromVector` | `KeyValueFromVector` | `0x52080` | `0x5f760` | @ |
| `ValidateScriptScope` | `ValidateScriptScope` | `0x5a830` | `0x5f3e0` | Ensure that an entity's script scope has been created |
| `GetScriptScope` | `GetScriptScope` | `0x54220` | `0x5f620` | Retrieve the script-side data associated with an entity |
| `GetScriptId` | `GetScriptId` | `0x51ce0` | `0x5f380` | Retrieve the unique identifier used to refer to the entity within the scripting system |

## CBaseFlex  (registro @ RVA 0x771a0, 3 entradas)

| Función | Interno | Nativa RVA | Thunk RVA | Ayuda |
|---|---|---|---|---|
| `GetCurrentScene` | `ScriptGetOldestScene` | `0x73510` | `0x75010` | Returns the instance of the oldest active scene entity (if any). |
| `GetSceneByIndex` | `ScriptGetSceneByIndex` | `0x73570` | `0x75070` | Returns the instance of the scene entity at the specified index. |
| `PlayScene` | `ScriptPlayScene` | `0x71e30` | `0x750e0` | Play the specified .vcd file. |

## CEnvEntityMaker  (registro @ RVA 0xbcc10, 4 entradas)

| Función | Interno | Nativa RVA | Thunk RVA | Ayuda |
|---|---|---|---|---|
| `SpawnEntity` | `SpawnEntityFromScript` | `0xbc290` | `0xbb900` | Create an entity at the location of the maker |
| `SpawnEntityAtEntityOrigin` | `SpawnEntityAtEntityOriginFromScript` | `0xbc2e0` | `0xbb930` | Create an entity at the location of a specified entity instance |
| `SpawnEntityAtNamedEntityOrigin` | `SpawnEntityAtNamedEntityOriginFromScript` | `0xbc390` | `0xbb960` | Create an entity at the location of a named entity |
| `SpawnEntityAtLocation` | `SpawnEntityAtLocationFromScript` | `0xbc430` | `0xbb990` | Create an entity at a specified location and orientaton, orientation is Euler angle in degrees (pitch, yaw, roll) |

## CPointScriptTemplate  (registro @ RVA 0x192360, 2 entradas)

| Función | Interno | Nativa RVA | Thunk RVA | Ayuda |
|---|---|---|---|---|
| `AddTemplate` | `AddTemplate` | `0x190fe0` | `0x18fcd0` | Add an entity to the template spawner |
| `SetGroupSpawnTables` | `SetGroupSpawnTables` | `0x18fbb0` | `0x18fd00` | Cache the group spawn tables |

## CBaseTrigger  (registro @ RVA 0x2052d0, 3 entradas)

| Función | Interno | Nativa RVA | Thunk RVA | Ayuda |
|---|---|---|---|---|
| `Enable` | `Enable` | `0x1f8b40` | `0x1fa4c0` |  |
| `Disable` | `Disable` | `0x1f8b60` | `0x1fa4c0` |  |
| `IsTouching` | `Script_IsTouching` | `0x1fc2b0` | `0x1fe520` | Is the passed entity touching this trigger? |

## Convars  (registro @ RVA 0x22bb20, 4 entradas)

| Función | Interno | Nativa RVA | Thunk RVA | Ayuda |
|---|---|---|---|---|
| `GetFloat` | `GetFloat` | `0x220b60` | `0x224790` | GetFloat(name) : returns the convar as a float. May return null if no such convar. |
| `GetStr` | `GetStr` | `0x224100` | `0x224790` | GetFloat(name) : returns the convar as a string. May return null if no such convar. |
| `GetClientConvarValue` | `GetClientConvarValue` | `0x21c270` | `0x2229a0` | GetClientConvarValue(name) : returns the convar value for the entindex as a string. |
| `SetValue` | `SetValue` | `0x220bb0` | `0x224800` | SetValue(name, value) : sets the value of the convar. Supported types are bool, int, float, string. |

## CScriptEntityOutputs  (registro @ RVA 0x22bcb0, 6 entradas)

| Función | Interno | Nativa RVA | Thunk RVA | Ayuda |
|---|---|---|---|---|
| `GetNumElements` | `GetNumElements` | `0x21e060` | `0x222a10` | Arguments: ( entity, outputName ) - returns the number of array elements |
| `GetOutputTable` | `GetOutputTable` | `0x220ce0` | `0x21f5e0` | Arguments: ( entity, outputName, table, arrayElement ) - returns a table of output information |
| `HasOutput` | `HasOutput` | `0x21e0c0` | `0x222a70` | Arguments: ( entity, outputName ) - returns true if the output exists |
| `HasAction` | `HasAction` | `0x21e110` | `0x222a70` | Arguments: ( entity, outputName ) - returns true if an action exists for the output |
| `AddOutput` | `AddOutput` | `0x21e170` | `0x21f630` | Arguments: ( entity, outputName, targetName, inputName, parameter, delay, timesToFire ) - add a new output to the entity |
| `RemoveOutput` | `RemoveOutput` | `0x21e230` | `0x21f6a0` | Arguments: ( entity, outputName, targetName, inputName, parameter ) - remove an output from the entity |

## CEntities  (registro @ RVA 0x22bee0, 11 entradas)

| Función | Interno | Nativa RVA | Thunk RVA | Ayuda |
|---|---|---|---|---|
| `First` | `First` | `0x21fc40` | `0x222ad0` | Begin an iteration over the list of entities |
| `Next` | `Next` | `0x21e2b0` | `0x222b30` | Continue an iteration over the list of entities, providing reference to a previously found entity |
| `FindByClassname` | `FindByClassname` | `0x21e300` | `0x222b90` | Find entities by class name. Pass 'null' to start an iteration, or reference to a previously found entity to continue a search |
| `FindByName` | `FindByName` | `0x21e360` | `0x222b90` | Find entities by name. Pass 'null' to start an iteration, or reference to a previously found entity to continue a search |
| `FindInSphere` | `FindInSphere` | `0x21e3c0` | `0x222bf0` | Find entities within a radius. Pass 'null' to start an iteration, or reference to a previously found entity to continue a search |
| `FindByTarget` | `FindByTarget` | `0x21e420` | `0x222b90` | Find entities by targetname. Pass 'null' to start an iteration, or reference to a previously found entity to continue a search |
| `FindByModel` | `FindByModel` | `0x21e480` | `0x222b90` | Find entities by model name. Pass 'null' to start an iteration, or reference to a previously found entity to continue a search |
| `FindByNameNearest` | `FindByNameNearest` | `0x21e4e0` | `0x222c80` | Find entities by name nearest to a point. |
| `FindByNameWithin` | `FindByNameWithin` | `0x21e520` | `0x222d10` | Find entities by name within a radius. Pass 'null' to start an iteration, or reference to a previously found entity to continue a search |
| `FindByClassnameNearest` | `FindByClassnameNearest` | `0x21e590` | `0x222c80` | Find entities by class name nearest to a point. |
| `FindByClassnameWithin` | `FindByClassnameWithin` | `0x21e5d0` | `0x222d10` | Find entities by class name within a radius. Pass 'null' to start an iteration, or reference to a previously found entity to continue a search |

## CNetPropManager  (registro @ RVA 0x22c2a0, 23 entradas)

| Función | Interno | Nativa RVA | Thunk RVA | Ayuda |
|---|---|---|---|---|
| `GetPropInt` | `GetPropInt` | `0x12a380` | `0x222da0` | Arguments: ( entity, propertyName ) |
| `GetPropFloat` | `GetPropFloat` | `0x12a3c0` | `0x222e00` | Arguments: ( entity, propertyName ) |
| `GetPropVector` | `GetPropVector` | `0x12a440` | `0x222e60` | Arguments: ( entity, propertyName ) |
| `GetPropEntity` | `GetPropEntity` | `0x12a400` | `0x222ec0` | Arguments: ( entity, propertyName ) - returns an entity |
| `GetPropString` | `GetPropString` | `0x12a490` | `0x222f20` | Arguments: ( entity, propertyName ) |
| `SetPropInt` | `SetPropInt` | `0x12a3a0` | `0x21f6e0` | Arguments: ( entity, propertyName, value ) |
| `SetPropFloat` | `SetPropFloat` | `0x12a3e0` | `0x21f730` | Arguments: ( entity, propertyName, value ) |
| `SetPropVector` | `SetPropVector` | `0x12a460` | `0x21f780` | Arguments: ( entity, propertyName, value ) |
| `SetPropEntity` | `SetPropEntity` | `0x12a420` | `0x21f7e0` | Arguments: ( entity, propertyName, value ) |
| `SetPropString` | `SetPropString` | `0x12a4b0` | `0x21f810` | Arguments: ( entity, propertyName, value ) |
| `GetPropIntArray` | `GetPropIntArray` | `0x1297e0` | `0x222f80` | Arguments: ( entity, propertyName, arrayElement ) |
| `GetPropFloatArray` | `GetPropFloatArray` | `0x1299e0` | `0x222ff0` | Arguments: ( entity, propertyName, arrayElement ) |
| `GetPropVectorArray` | `GetPropVectorArray` | `0x129cd0` | `0x223070` | Arguments: ( entity, propertyName, arrayElement ) |
| `GetPropEntityArray` | `GetPropEntityArray` | `0x129b40` | `0x2230e0` | Arguments: ( entity, propertyName, arrayElement ) - returns an entity |
| `GetPropStringArray` | `GetPropStringArray` | `0x129e90` | `0x223150` | Arguments: ( entity, propertyName, arrayElement ) |
| `SetPropIntArray` | `SetPropIntArray` | `0x1298f0` | `0x21f840` | Arguments: ( entity, propertyName, value, arrayElement ) |
| `SetPropFloatArray` | `SetPropFloatArray` | `0x129a80` | `0x21f8b0` | Arguments: ( entity, propertyName, value, arrayElement ) |
| `SetPropVectorArray` | `SetPropVectorArray` | `0x129dc0` | `0x21f910` | Arguments: ( entity, propertyName, value, arrayElement ) |
| `SetPropEntityArray` | `SetPropEntityArray` | `0x129c00` | `0x21f980` | Arguments: ( entity, propertyName, value, arrayElement ) |
| `SetPropStringArray` | `SetPropStringArray` | `0x129f60` | `0x21f9d0` | Arguments: ( entity, propertyName, value, arrayElement ) |
| `GetPropArraySize` | `GetPropArraySize` | `0x12a080` | `0x222da0` | Arguments: ( entity, propertyName ) |
| `HasProp` | `HasProp` | `0x12a0f0` | `0x2231c0` | Arguments: ( entity, propertyName ) |
| `GetPropType` | `GetPropType` | `0x12a150` | `0x222f20` | Arguments: ( entity, propertyName ) - return the prop type as a string |

## CScriptResponseCriteria  (registro @ RVA 0x22ca30, 3 entradas)

| Función | Interno | Nativa RVA | Thunk RVA | Ayuda |
|---|---|---|---|---|
| `GetValue` | `GetValue` | `0x21e690` | `0x223220` | Arguments: ( entity, criteriaName ) - returns a string |
| `GetTable` | `GetTable` | `0x21e740` | `0x21fa20` | Arguments: ( entity, table ) - returns a table of all criteria |
| `HasCriterion` | `HasCriterion` | `0x21e800` | `0x223280` | Arguments: ( entity, criteriaName ) - returns true if the criterion exists |

## CDirector  (registro @ RVA 0x273220, 56 entradas)

| Función | Interno | Nativa RVA | Thunk RVA | Ayuda |
|---|---|---|---|---|
| `ResetMobTimer` | `ResetMobTimer` | `0x262fd0` | `0x25fbd0` | Trigger a mob as soon as possible when in BUILD_UP |
| `ResetSpecialTimers` | `ResetSpecialTimers` | `0x263040` | `0x25fbd0` | Reset all special timers (by type and by slot) so that hopefully mobs will spawn asap |
| `PlayMegaMobWarningSounds` | `PlayMegaMobWarningSounds` | `0x25cef0` | `0x25fbd0` | Plays a horde scream sound and asks survivors to speak 'incoming horde' lines |
| `GetAveragedSurvivorSpan` | `GetAveragedSurvivorSpan` | `0x25b970` | `0x2678f0` | Get the distance between the lead and trailing survivors, smoothed over time |
| `GetAveragedSurvivorSpeed` | `GetAveragedSurvivorSpeed` | `0x25b980` | `0x2678f0` | Get the rate at which the lead survivor is moving along the flow, smoothed over time |
| `GetFurthestSurvivorFlow` | `GetFurthestSurvivorFlow` | `0x25b990` | `0x2678f0` | Get the maximum distance along the flow that the survivors have reached |
| `HasAnySurvivorLeftSafeArea` | `HasAnySurvivorLeftSafeArea` | `0x25cb30` | `0x267950` | True when one or more survivors have left the starting safe area |
| `GetGameMode` | `GetGameMode` | `0x25bf60` | `0x2679b0` | Get the current game mode |
| `GetGameModeBase` | `GetGameModeBase` | `0x25bfa0` | `0x2679b0` | Get the current base game mode |
| `GetMapName` | `GetMapName` | `0x25c000` | `0x2679b0` | Get the current game mode |
| `GetSurvivorSet` | `GetSurvivorSet` | `0x25c070` | `0x267a10` | 1=L4D1 Survivors, 2=L4D2 Survivors |
| `IsL4D1Campaign` | `IsL4D1Campaign` | `0x25c080` | `0x267950` | Return true is the current campaign is originally from L4D1 |
| `IsSinglePlayerGame` | `IsSinglePlayerGame` | `0x25c020` | `0x267950` | Return true if game is in single player |
| `IsPlayingOnConsole` | `IsPlayingOnConsole` | `0x25c090` | `0x267950` | Return true if game is running on a console (such as Xbox 360) |
| `L4D1SurvivorGiveItem` | `L4D1SurvivorGiveItem` | `0x25cf00` | `0x25fbd0` | Let the L4D1 survivors know that now is a good time to give the players an item |
| `IsAnySurvivorInCombat` | `IsAnySurvivorInCombat` | `0x262d60` | `0x267950` | Returns true if any survivor recently dealt or took damage |
| `IsTankInPlay` | `IsTankInPlay` | `0x25b9c0` | `0x267950` | Returns true if any tanks are aggro on survivors |
| `GetHoldoutCooldownEndTime` | `GetHoldoutCooldownEndTime` | `0x25be10` | `0x2678f0` | Get the end time of the cooldown timer |
| `SetHoldoutCooldownEndTime` | `SetHoldoutCooldownEndTime` | `0x25be20` | `0x25fc00` | Set the end time of the cooldown timer |
| `ForceNextStage` | `ForceNextStage` | `0x25be40` | `0x25fbd0` | Push the ScriptedMode to next stage - i.e. request GNSS be called |
| `ClearCachedBotQueries` | `ClearCachedBotQueries` | `0x25be50` | `0x25fbd0` | Mark all cached bot query results as invalid |
| `WarpAllSurvivorsToCheckpoint` | `WarpAllSurvivorsToCheckpoint` | `0x25be60` | `0x25fbd0` | Warp the survivors to the next checkpoint |
| `WarpAllSurvivorsToBattlefield` | `WarpAllSurvivorsToBattlefield` | `0x25be70` | `0x25fbd0` | Warp the survivors to the crescendo event |
| `WarpAllSurvivorsToFinale` | `WarpAllSurvivorsToFinale` | `0x25be80` | `0x25fbd0` | Warp the survivors to the finale area |
| `AreAllSurvivorsInFinaleArea` | `AreAllSurvivorsInFinaleArea` | `0x262a30` | `0x267950` | True when all survivors are within the finale area |
| `AreTeamsFlipped` | `AreTeamsFlipped` | `0x25c1e0` | `0x267950` | True when teams are flipped in Versus modes |
| `GetMapNumber` | `GetMapNumber` | `0x25cc30` | `0x267a10` | Return the current map number |
| `IsAnySurvivorBypassingTank` | `IsAnySurvivorBypassingTank` | `0x25c890` | `0x267950` | True when one or more survivors are bypassing the Tank |
| `IsAnySurvivorInExitCheckpoint` | `IsAnySurvivorInExitCheckpoint` | `0x2624d0` | `0x267950` | True when one or more survivors are in the exit checkpoint |
| `IsAnySurvivorInStartArea` | `IsAnySurvivorInStartArea` | `0x262470` | `0x267950` | True when one or more survivors are in the starting safe area |
| `IsFinale` | `IsFinale` | `0x25c710` | `0x267950` | True when the finale has started |
| `IsFinaleEscapeInProgress` | `IsFinaleEscapeInProgress` | `0x25c790` | `0x267950` | True when the finale escape is in progress |
| `IsFinaleVehicleReady` | `IsFinaleVehicleReady` | `0x261da0` | `0x267950` | True when the finale vehicle is ready |
| `IsFirstMapInScenario` | `IsFirstMapInScenario` | `0x25c620` | `0x267950` | True if the first map in a scenario |
| `IsPlayingIntro` | `IsPlayingIntro` | `0x25bf50` | `0x267950` | True if the intro is currently playing |
| `IsSessionStartMap` | `IsSessionStartMap` | `0x25bf30` | `0x267950` | True if the map is the start of the session |
| `GetTotalElapsedMissionTime` | `GetTotalElapsedMissionTime` | `0x25dc60` | `0x267a10` | Returns the total elapsed mission time |
| `IsFinaleWon` | `IsFinaleWon` | `0x25c770` | `0x267950` | Returns true if the finale has been won |
| `GetMissionWipes` | `GetMissionWipes` | `0x25c680` | `0x267a10` | Returns the current number of mission wipes |
| `AreAllSurvivorsInBattlefield` | `ScriptAreAllSurvivorsInBattlefield` | `0x25c1d0` | `0x267950` | Returns true if all Survivors are in the battlefield |
| `GetClosestCharacterWhoIsIT` | `ScriptGetClosestCharacterWhoIsIT` | `0x25c0c0` | `0x267a70` | Returns the closest character who is IT |
| `GetClosestSurvivor` | `ScriptGetClosestSurvivorOrigin` | `0x25c140` | `0x267ad0` | Returns the closest Survivor to the passed origin |
| `GetHighestFlowSurvivor` | `ScriptGetHighestFlowSurvivor` | `0x25c170` | `0x267b70` | Returns the Survivor with the highest flow |
| `GetLowestFlowSurvivor` | `ScriptGetLowestFlowSurvivor` | `0x25c190` | `0x267b70` | Returns the Survivor with the lowest flow |
| `GetRandomSurvivor` | `ScriptGetRandomSurvivor` | `0x25c1b0` | `0x267b70` | Returns a random Survivor |
| `IsLocationFoggedToSurvivors` | `ScriptIsLocationFoggedToSurvivors` | `0x268b10` | `0x267bd0` | Returns true if the passed location is fogged to Survivors |
| `GetTimeSinceSpecialZombieKilled` | `ScriptGetTimeSinceSpecialZombieKilled` | `0x260790` | `0x267c50` | Returns the time since the passed zombie type was killed |
| `RegisterForbiddenTarget` | `ScriptRegisterForbiddenTarget` | `0x26fa10` | `0x25fc50` | Registers a target entity as forbidden |
| `UnregisterForbiddenTarget` | `ScriptUnregisterForbiddenTarget` | `0x268b20` | `0x25fc50` | Unregisters a target entity as forbidden |
| `GetClosestActivePipeBomb` | `ScriptGetClosestActivePipeBomb` | `0x264ab0` | `0x267cc0` | Returns the closest active pipe bomb from this origin |
| `GetPendingMobCount` | `ScriptGetPendingMobCount` | `0x25c0a0` | `0x267a10` | Returns tnumber of infected waiting to spawn |
| `GetCommonInfectedCount` | `ScriptGetCommonInfectedCount` | `0x25c0b0` | `0x267a10` | Returns number fo infected currently spawned |
| `UserDefinedEvent1` | `ScriptUserDefinedEvent1` | `0x25d5d0` | `0x25fbd0` | generic user defined event fired from a squirrel script |
| `UserDefinedEvent2` | `ScriptUserDefinedEvent2` | `0x25d610` | `0x25fbd0` | generic user defined event fired from a squirrel script |
| `UserDefinedEvent3` | `ScriptUserDefinedEvent3` | `0x25d650` | `0x25fbd0` | generic user defined event fired from a squirrel script |
| `UserDefinedEvent4` | `ScriptUserDefinedEvent4` | `0x25d690` | `` | generic user defined event fired from a squirrel script |

## CInfoItemPosition  (registro @ RVA 0x29b220, 5 entradas)

| Función | Interno | Nativa RVA | Thunk RVA | Ayuda |
|---|---|---|---|---|
| `SetGroup` | `SetGroup` | `0x29ae40` | `0x29af90` | Set the group number for this item position |
| `GetGroup` | `GetGroup` | `0x29ae50` | `0x29b020` | Get the group number for this item position |
| `SetRarity` | `SetRarity` | `0x29ae60` | `0x29af90` | Set the rarity for this item position |
| `GetRarity` | `GetRarity` | `0x29ae70` | `0x29b020` | Get the rarity for this item position |
| `GetReplaceParm` | `GetReplaceParm` | `0x29af30` | `0x29b080` | Get a replacement parameter by index |

## CPointScriptUseTarget  (registro @ RVA 0x2bfac0, 7 entradas)

| Función | Interno | Nativa RVA | Thunk RVA | Ayuda |
|---|---|---|---|---|
| `SetProgressBarText` | `ScriptSetUseString` | `0x2bee00` | `0x2be8f0` | Set the display text on the progress bar. |
| `SetProgressBarSubText` | `ScriptSetUseSubString` | `0x2beda0` | `0x2be8f0` | Set the display subtext on the progress bar. |
| `SetProgressBarFinishTime` | `ScriptSetUseTime` | `0x2be6b0` | `0x2be920` | Set the time required to use this button. If '0', no progress bar will be displayed. |
| `SetProgressBarCurrentProgress` | `ScriptSetPreviousProgress` | `0x2bed20` | `0x2be920` | Set the ammount of time has been 'used' so far. |
| `StopUse` | `StopUse` | `0x2bee60` | `0x2bea20` | Stop the current use action. |
| `GetUseModelName` | `GetUseModelName` | `0x2be6d0` | `0x2bea80` | Get the name of the use model. |
| `CanShowBuildPanel` | `CanShowBuildPanel` | `0x2becd0` | `0x2be970` | Set whether the pop-up build panel should appear. |

## Decider  (registro @ RVA 0x2c4a90, 3 entradas)

| Función | Interno | Nativa RVA | Thunk RVA | Ayuda |
|---|---|---|---|---|
| `AddRule` | `Binding_AddRuleFromScript` | `0x2c4800` | `0x2c33d0` | AddRule(CRule) : Add a CRule object (defined in rulescript_base.nut)  |
| `FindBestMatch` | `Binding_FindBestMatch` | `0x2c3b00` | `0x2c3430` | Binding_FindBestMatch(query) : Query the database and return the best result found. If multiple of equal score found, an arbitrary one returns.  |
| `FindAllMatches` | `Binding_FindAllMatches` | `0x2c3bb0` | `0x2c3490` | Binding_FindAllMatches(query,leeway) : Returns an array of all matching responses. If leeway is nonzero, all results scoring within 'leeway' of the best score return.  |

## AI_Response  (registro @ RVA 0x2c4bf0, 1 entradas)

| Función | Interno | Nativa RVA | Thunk RVA | Ayuda |
|---|---|---|---|---|
| `GetMatchScore` | `GetMatchScore` | `0x28b80` | `0x2c3510` | Relative score of this match's quality (based on number of criteria matched) |

## TerrorNavArea  (registro @ RVA 0x2f3780, 68 entradas)

| Función | Interno | Nativa RVA | Thunk RVA | Ayuda |
|---|---|---|---|---|
| `GetID` | `ScriptGetID` | `` | `0x2e8fd0` | Get area ID. |
| `GetAttributes` | `GetAttributes` | `0x124610` | `0x2e9030` | Get area attribute bits |
| `SetAttributes` | `SetAttributes` | `0x124600` | `0x2e41e0` | Set area attribute bits |
| `HasAttributes` | `HasAttributes` | `0x25b960` | `0x2e9090` | Has area attribute bits |
| `RemoveAttributes` | `RemoveAttributes` | `0x196600` | `0x2e41e0` | Removes area attribute bits |
| `GetCenter` | `GetCenter` | `0x256fd0` | `0x2e9100` | Get center origin of area |
| `GetCorner` | `ScriptGetCorner` | `0x2e3020` | `0x2e9160` | ( corner ) - Get corner origin of area |
| `FindRandomSpot` | `FindRandomSpot` | `0x2e3150` | `0x2e91d0` | Get random origin within extent of area |
| `ConnectTo` | `ScriptConnectToArea` | `0x2e2d10` | `0x2e4220` | ( area, dir ) - Connect this area to given area in given direction |
| `Disconnect` | `ScriptDisconnectArea` | `0x2e2d60` | `0x2e4270` | ( area ) - Disconnect this area from given area |
| `IsConnected` | `ScriptIsConnectedArea` | `0x2e2d90` | `0x2e9230` | ( area, dir ) - Return true if given area is connected in given direction |
| `ConnectToLadder` | `ScriptConnectToLadder` | `0x2e3a50` | `0x2e4270` | ( ladder, dir ) - Connect this area to given ladder |
| `DisconnectLadder` | `ScriptDisconnectLadder` | `0x2e3aa0` | `0x2e4270` | ( ladder ) - Disconnect this area from given ladder |
| `IsConnectedLadder` | `ScriptIsConnectedLadder` | `0x2e3af0` | `0x2e9230` | ( ladder, dir ) - Return true if given area is connected to ladder in given direction |
| `IsDamaging` | `IsDamaging` | `0x2b6010` | `0x2e92a0` | Return true if continuous damage (ie: fire) is in this area |
| `MarkAsDamaging` | `MarkAsDamaging` | `0xce300` | `0x2e42a0` | ( duration ) - Mark this area is damaging for the next 'duration' seconds |
| `IsBlocked` | `IsBlocked` | `0x477fb0` | `0x2e9300` | ( team ) - Return true if team is blocked in this area |
| `MarkAsBlocked` | `ScriptMarkAsBlocked` | `0x2e2dd0` | `0x2e42f0` | ( team ) - Mark this area as blocked for team |
| `GetAdjacentCount` | `ScriptGetAdjacentCount` | `0x2e3040` | `0x2e9380` | ( dir ) - Get the number of adjacent areas in the given direction |
| `GetAdjacentAreas` | `ScriptGetAdjacentAreas` | `0x2e85e0` | `0x2e4330` | ( dir, table ) - Fills a passed in table with all adjacent areas in the given direction |
| `GetAdjacentArea` | `ScriptGetAdjacentArea` | `0x2e3960` | `0x2e93f0` | ( dir, n ) - Return the i'th adjacent area in the given direction |
| `GetRandomAdjacentArea` | `ScriptGetRandomAdjacentArea` | `0x2e39e0` | `0x2e9470` | ( dir ) - Return a random adjacent area in the given direction |
| `GetIncomingConnections` | `ScriptGetIncomingConnections` | `0x2e8740` | `0x2e4330` | ( dir, table ) - Fills a passed in table with areas connected TO this area by a ONE-WAY link (ie: we have no connection back to them) |
| `AddIncomingConnection` | `ScriptAddIncomingConnection` | `0x2e2ce0` | `0x2e4220` | ( area, dir ) - Add areas that connect TO this area by a ONE-WAY link |
| `GetPlaceName` | `ScriptGetPlaceName` | `0x2e2df0` | `0x2e94e0` | Get place name |
| `SetPlaceName` | `ScriptSetPlaceName` | `0x2e2e10` | `0x2e4370` | ( name ) - Set place name |
| `ComputeDirection` | `ScriptComputeDirection` | `0x2e2eb0` | `0x2e9540` | ( point ) - Return direction from this area to the given point |
| `GetLadders` | `ScriptGetLadders` | `0x2e88a0` | `0x2e4330` | ( table ) - Fills a passed in table of ladders in direction |
| `GetPlayerCount` | `ScriptGetPlayerCount` | `0x2e2480` | `0x2e9380` | ( team ) - Return number of players of given team currently within this area (team of zero means any/all) |
| `IsOverlapping` | `ScriptIsOverlapping` | `0x2e2e50` | `0x2e95b0` | ( area ) - Return true if 'area' overlaps our 2D extents |
| `IsOverlappingOrigin` | `ScriptIsOverlappingOrigin` | `0x2e24b0` | `0x2e9610` | ( pos, tolerance ) - Return true if 'pos' is within 2D extents of area |
| `IsPotentiallyVisibleToTeam` | `IsPotentiallyVisibleToTeam` | `0x2e7f30` | `0x2e96a0` | ( team ) - Return true if any portion of this area is visible to anyone on the given team |
| `IsCompletelyVisibleToTeam` | `IsCompletelyVisibleToTeam` | `0x2e8190` | `0x2e96a0` | ( team ) - Return true if given area is completely visible from somewhere in this area by someone on the team |
| `IsEdge` | `ScriptIsEdge` | `0x2e24d0` | `0x2e96a0` | ( dir ) - Return true if there are no bi-directional links on the given side |
| `HasAvoidanceObstacle` | `HasAvoidanceObstacle` | `0x2e2400` | `0x2e9710` | ( maxheight ) - Returns true if there's a large, immobile object obstructing this area |
| `MarkObstacleToAvoid` | `MarkObstacleToAvoid` | `0x4764a0` | `0x2e42a0` | ( height ) - Marks the obstructed status of the nav area |
| `Contains` | `ScriptContains` | `0x2e2e80` | `0x2e95b0` | ( area ) - Return true if other area is on or above this area, but no others |
| `ContainsOrigin` | `ScriptContainsOrigin` | `0x2e24e0` | `0x2e9790` | ( point ) - Return true if given point is on or above this area, but no others |
| `GetParent` | `ScriptGetParent` | `0x2e3b50` | `0x2e9800` | Returns the area just prior to this one in the search path |
| `GetParentHow` | `ScriptGetParentHow` | `0x2e24f0` | `0x2e8fd0` | Returns how we get from parent to us |
| `DebugDrawFilled` | `DrawFilled` | `0x2e2fd0` | `0x2e43a0` | Draw area as a filled rect of the given color |
| `UnblockArea` | `ScriptUnblockArea` | `0x2e2ee0` | `0x2e4450` | Unblocks this area |
| `IsRoughlySquare` | `IsRoughlySquare` | `0x4753b0` | `0x2e92a0` | Return true if this area is approximately square |
| `IsFlat` | `IsFlat` | `0x4755e0` | `0x2e92a0` | Return true if this area is approximately flat |
| `IsDegenerate` | `IsDegenerate` | `0x257000` | `0x2e92a0` | Return true if this area is badly formed |
| `IsVisible` | `ScriptIsVisible` | `0x2e49f0` | `0x2e9790` | ( point ) - Return true if area is visible from the given eyepoint |
| `GetSizeX` | `GetSizeX` | `0x256fb0` | `0x2e9860` | Return the area size along the X axis |
| `GetSizeY` | `GetSizeY` | `0x256fc0` | `0x2e9860` | Return the area size along the Y axis |
| `GetZ` | `ScriptGetZ` | `0x2e2500` | `0x2e98c0` | ( pos ) - Return Z of area at (x,y) of 'pos' |
| `GetDistanceSquaredToPoint` | `GetDistanceSquaredToPoint` | `0x476cb0` | `0x2e9930` | ( pos ) - Return shortest distance between point and this area |
| `GetSpawnAttributes` | `ScriptGetSpawnAttributes` | `0x2e3050` | `0x2e8fd0` | Get spawn attribute bits |
| `HasSpawnAttributes` | `ScriptHasSpawnAttributes` | `0x2e3060` | `0x2e96a0` | ( attributes ) - Has spawn attribute bits |
| `SetSpawnAttributes` | `ScriptSetSpawnAttributes` | `0x2e3080` | `0x2e42f0` | ( attributes ) - Set spawn attribute bits |
| `RemoveSpawnAttributes` | `ScriptRemoveSpawnAttributes` | `0x2e3090` | `0x2e42f0` | ( attributes ) - Remove spawn attribute bits |
| `IsUnderwater` | `IsUnderwater` | `0x290500` | `0x2e92a0` | Return true if area is underwater |
| `IsCoplanar` | `ScriptIsCoplanar` | `0x2f5630` | `0x2e95b0` | ( area ) - Return true if this area and given area are approximately co-planar |
| `RemoveOrthogonalConnections` | `ScriptRemoveOrthogonalConnections` | `0x2e2ef0` | `0x2e42f0` | ( dir ) - Removes all connections in directions to left and right of specified direction |
| `GetAvoidanceObstacleHeight` | `GetAvoidanceObstacleHeight` | `0x2e2430` | `0x2e9860` | Returns the maximum height of the obstruction above the ground |
| `GetElevator` | `ScriptGetElevator` | `0x2e30b0` | `0x2e9800` | Returns the elevator if in an elevator's path |
| `GetElevatorAreas` | `ScriptGetElevatorAreas` | `0x2ec7d0` | `0x2e4270` | ( table ) - Fills table with a collection of areas reachable via elevator from this area |
| `IsSpawningAllowed` | `IsSpawningAllowed` | `0x2e36c0` | `0x2e99a0` | Returns true if spawning is allowed |
| `MarkAreaNotCleared` | `MarkAreaNotCleared` | `0x2e57c0` | `0x2e4450` | Mark this area as not cleared |
| `GetDoor` | `ScriptGetDoor` | `0x2e4a10` | `0x2e9800` | Returns the door entity above the area |
| `IsCleared` | `ScriptIsCleared` | `0x2e3ba0` | `0x2e95b0` | ( player ) - Returns true if this area has been cleared for the player |
| `MarkAreaCleared` | `ScriptMarkAreaCleared` | `0x2eed90` | `0x2e4270` | ( player ) - Mark this area as cleared for the player |
| `GetTimeSinceCleared` | `GetTimeSinceCleared` | `0x2e4a50` | `0x2e9a00` | Returns the time since the area was cleared |
| `IsBottleneck` | `IsBottleneck` | `0x2e3650` | `0x2e99a0` | Returns true if area is a bottleneck |
| `IsValidForWanderingPopulation` | `IsValidForWanderingPopulation` | `0x2e2610` | `` | Returns true if area is valid for wandering population |

## CTerrorPlayer  (registro @ RVA 0x330790, 50 entradas)

| Función | Interno | Nativa RVA | Thunk RVA | Ayuda |
|---|---|---|---|---|
| `IsSurvivor` | `IsOnASurvivorTeam` | `0xedd0` | `0x30ba30` | On the survivor team (Otherwise, infected). |
| `GetPlayerName` | `GetPlayerName` | `0x2fde70` | `0x30ba90` | Get the player's name |
| `GetNetworkIDString` | `GetNetworkIDString` | `0x16dc00` | `0x30ba90` | Get the player's network (i.e. Steam) ID. |
| `GiveAmmo` | `ScriptGivePrimaryAmmo` | `0x2fb1c0` | `0x304bd0` | Give this much ammo for your primary weapon |
| `GiveItem` | `ScriptGiveNamedItem` | `0x2fa4b0` | `0x304c10` | Give an item/weapon to the player |
| `GiveItemWithSkin` | `ScriptGiveNamedItemWithSkin` | `0x30c390` | `0x304c40` | Give an item/weapon to the player with a skin value |
| `GiveUpgrade` | `ScriptAddUpgrade` | `0x309a60` | `0x304bd0` | Give a weapon upgrade by name |
| `RemoveUpgrade` | `ScriptRemoveUpgrade` | `0x2fdf80` | `0x304bd0` | Remove a weapon upgrade by name |
| `GetButtonMask` | `ScriptGetButtons` | `0x2fa4d0` | `0x30baf0` | Get the player's mask of pressed buttons |
| `GetSurvivorSlot` | `GetSurvivorSlot` | `0x301fc0` | `0x30baf0` | Get the player's slot |
| `GetPlayerUserId` | `ScriptGetPlayerUserId` | `0x3050a0` | `0x30baf0` | Get the player's userID. |
| `GetActiveWeapon` | `ScriptGetActiveWeapon` | `0x2fdf20` | `0x30bb50` | Get the player's active weapon |
| `GetHealthBuffer` | `GetHealthBuffer` | `0x2fdde0` | `0x30bbb0` | Get Player Health Buffer - from pills or adrenalin etc |
| `SetHealthBuffer` | `SetHealthBuffer` | `0x315710` | `0x304c90` | Set Player Health Buffer - from pills or adrenalin etc |
| `SetReviveCount` | `SetCurrentReviveCount` | `0x258590` | `0x304bd0` | Set the number of times the player has been revived |
| `ReviveFromIncap` | `OnRevived` | `0x2fde50` | `0x304ce0` | Revive an incapped player |
| `ReviveByDefib` | `ScriptReviveByDefibrillator` | `0x31f940` | `0x304ce0` | Revive a dead player by defibrillator |
| `GetZombieType` | `GetZombieClass` | `0x2d2840` | `0x30bc10` | If an infected, find out what type |
| `IsIncapacitated` | `IsIncapacitated` | `0x2fde30` | `0x30ba30` | Is the player currently incapacitated |
| `IsDying` | `IsDying` | `0x16bb10` | `0x30bc70` | Player is dying, but not dead yet |
| `IsDead` | `IsDead` | `0x16bb20` | `0x30bc70` | Is the player dead |
| `IsHangingFromLedge` | `IsHangingFromLedge` | `0xf37f0` | `0x30ba30` | Is the player currently hanging from a ledge |
| `IsGhost` | `IsGhost` | `0x2fddd0` | `0x30ba30` | Is Player a Ghost |
| `UseAdrenaline` | `OnAdrenalineUsed` | `0x318870` | `0x304c90` | Cause the effect of Adrenaline - but no HP (SetHealthBuffer for that) - this is just speed! |
| `HitWithVomit` | `ScriptHitWithVomit` | `0x3196b0` | `0x304ce0` | Cause the vomit effect and make a player IT |
| `EyePosition` | `EyePosition` | `0x2fde10` | `0x30bcd0` | Try and get the current eye position |
| `EyeAngles` | `EyeAngles` | `0x2fde40` | `0x30bd30` | Try and get the current Eye Angles |
| `TryGetPathableLocationWithin` | `TryGetPathableLocationWithin` | `0x3228a0` | `0x30bd90` | Get a pathable location within this radius |
| `GetSenseFlags` | `GetSenseFlags` | `0x2fa490` | `0x30baf0` | Get the current bits for the bot sense flags |
| `SetSenseFlags` | `SetSenseFlags` | `0x2fa4a0` | `0x304bd0` | Set the current bits for the bot sense flags - this is a SET, not an or |
| `Stagger` | `ScriptStaggerPlayer` | `0x32d840` | `0x304d10` | Stagger a player, optionally from a vector position |
| `DropItem` | `ScriptDropItem` | `0x2fbe10` | `0x304c10` | Make the player drop an item/weapon |
| `SwitchToItem` | `ScriptSwitchToItem` | `0x2fbe50` | `0x30be10` | Make the player switch to an item/weapon |
| `IsSuppressingFallingDamage` | `SuppressFallingDamage` | `0x11e830` | `0x30ba30` | Returns true if falling damage is currently suppressed |
| `SnapEyeAngles` | `SnapEyeAngles` | `0x169650` | `0x304d60` | Sets the view angles. |
| `IsOnFire` | `IsOnFire` | `0x31550` | `0x30be70` | Returns whether a player is on fire |
| `Extinguish` | `Extinguish` | `0x2fde20` | `0x304ce0` | Extinguish a burning player |
| `GetLastKnownArea` | `ScriptGetLastKnownArea` | `0x2fa470` | `0x30bb50` | Return the last nav area occupied - NULL if unknown |
| `IsIT` | `IsIT` | `0x2fde60` | `0x30ba30` | Return true if currently IT from bile |
| `IsAdrenalineActive` | `IsAdrenalineActive` | `0x2c8e90` | `0x30ba30` | Return true if adrenaline is active |
| `IsGettingUp` | `IsGettingUp` | `0x2c80f0` | `0x30ba30` | Return true if player is currently getting up |
| `IsImmobilized` | `IsImmobilized` | `0x2fde00` | `0x30ba30` | Return true if currently immobilized |
| `IsInCombat` | `ScriptIsInCombat` | `0x309a50` | `0x30ba30` | Return true if currently in combat |
| `IsOnThirdStrike` | `IsOnThirdStrike` | `0x303a90` | `0x30ba30` | Return true if on third-strike |
| `GetSpecialInfectedDominatingMe` | `ScriptGetSpecialInfectedDominatingMe` | `0x2fdfb0` | `0x30bb50` | Get the Special Infected dominating this Survivor |
| `IsDominatedBySpecialInfected` | `IsDominatedBySpecialInfected` | `0x2cb330` | `0x30ba30` | Return true if being dominated by a Special Infected |
| `IsFiringWeapon` | `IsFiringWeapon` | `0x302340` | `0x30ba30` | Return true if player is firing a weapon |
| `IsStaggering` | `IsStaggering` | `0x2ca0e0` | `0x30ba30` | Return true if player is staggering |
| `GetAliveDuration` | `GetAliveDuration` | `0x2fddf0` | `0x30bed0` | Returns the time the character has been alive (only valid when alive) |
| `HasEverBeenInjured` | `HasEverBeenInjured` | `0x2fddc0` | `0x30bf30` | Returns true if the character has ever been injured by a member of the given team |

## CTerrorWeapon  (registro @ RVA 0x3f2d60, 10 entradas)

| Función | Interno | Nativa RVA | Thunk RVA | Ayuda |
|---|---|---|---|---|
| `GetMaxClip1` | `GetMaxClip1` | `0x3ece30` | `0x3f0070` |  |
| `GetMaxClip2` | `GetMaxClip2` | `0x3ece50` | `0x3f0070` |  |
| `GetDefaultClip1` | `GetDefaultClip1` | `0x3ece10` | `0x3f0070` |  |
| `GetDefaultClip2` | `GetDefaultClip2` | `0x3ece20` | `0x3f0070` |  |
| `Clip1` | `Clip1` | `0x1d0cc0` | `0x3f0070` |  |
| `Clip2` | `Clip2` | `0x3ed5e0` | `0x3f0070` |  |
| `GiveDefaultAmmo` | `GiveDefaultAmmo` | `0x4cb30` | `0x3ed5f0` |  |
| `Reload` | `Reload` | `0x3ece40` | `0x3f00d0` |  |
| `SetClip1` | `ScriptSetClip1` | `0x3f0720` | `0x3ed620` |  |
| `SetClip2` | `ScriptSetClip2` | `0x3f0770` | `0x3ed620` |  |

## CNavLadder  (registro @ RVA 0x49f050, 15 entradas)

| Función | Interno | Nativa RVA | Thunk RVA | Ayuda |
|---|---|---|---|---|
| `GetID` | `ScriptGetID` | `0x49cee0` | `0x49e220` | Get ladder ID. |
| `ConnectTo` | `ScriptConnectTo` | `0x49dcb0` | `0x49ddf0` | Connect this ladder to given area |
| `Disconnect` | `ScriptDisconnect` | `0x49dd00` | `0x49ddf0` | Disconnect this ladder from given area |
| `IsConnected` | `ScriptIsConnected` | `0x49dd50` | `0x49e280` | Return true if given ladder is connected in given direction |
| `GetBottomOrigin` | `ScriptGetBottomOrigin` | `0x49cef0` | `0x49e2f0` | World coords of the bottom of the ladder |
| `GetTopOrigin` | `ScriptGetTopOrigin` | `0x49cf10` | `0x49e2f0` | World coords of the top of the ladder |
| `GetBottomArea` | `ScriptGetBottomArea` | `0x49d0d0` | `0x49e350` | Area of the bottom of the ladder |
| `GetTopArea` | `ScriptGetTopArea` | `0x49d0e0` | `0x49e350` | Area of the top of the ladder |
| `IsUsableByTeam` | `IsUsableByTeam` | `0x2d1c20` | `0x49e3b0` | Returns true if ladder is usable for team |
| `GetLadderEntity` | `ScriptGetLadderEntity` | `0x49ddb0` | `0x49e350` | Returns the ladder entity |
| `IsInUse` | `ScriptIsInUse` | `0x49e1a0` | `0x49e420` | Return true if someone is on this ladder (other than 'ignore') |
| `GetLength` | `ScriptGetLength` | `0x49cf30` | `0x49e480` | Return the length of the ladder |
| `GetWidth` | `ScriptGetWidth` | `0x49cf40` | `0x49e480` | Return the width of the ladder |
| `GetDir` | `ScriptGetDir` | `0x49d0f0` | `0x49e220` | Return the way the ladder faces (ie: surface normal of climbable side) |
| `GetPosAtHeight` | `GetPosAtHeight` | `0x49dbd0` | `0x49e4e0` | Return x,y coordinate of the ladder at a given height |

## CNavMesh  (registro @ RVA 0x4a6bb0, 20 entradas)

| Función | Interno | Nativa RVA | Thunk RVA | Ayuda |
|---|---|---|---|---|
| `UnblockRescueVehicleNav` | `UnblockRescueVehicleNav` | `0x4a0340` | `0x4a0e10` | Unblock the rescue vehicle nav areas so bots can path through them |
| `GetNavAreaByID` | `ScriptGetNavAreaByID` | `0x4a0350` | `0x4a3420` | Arguments: ( areaID ) - get nav area by ID |
| `GetLadderByID` | `ScriptGetLadderByID` | `0x4a25c0` | `0x4a3420` | Arguments: ( ladderID ) - get nav ladder by ID |
| `GetNavArea` | `ScriptGetNavArea` | `0x4a2610` | `0x4a3490` | Arguments: ( origin, flBeneath ) - given a position in the world, return the nav area that is closest to or below that height. |
| `GetNearestNavArea` | `ScriptGetNearestNavArea` | `0x4a2640` | `0x4a3520` | Arguments: ( origin, maxDist, checkLOS, checkGround ) - given a position in the world, return the nav area that is closest to or below that height. |
| `GetNavAreaCount` | `ScriptGetNavAreaCount` | `0x49f510` | `0x4a35d0` | return total number of nav areas |
| `GetNavAreasInRadius` | `GetNavAreasInRadius` | `0x4a4b40` | `0x4a0e40` | Arguments: ( origin, radius, table ) - fills a passed in table of nav areas within radius |
| `FindNavAreaAlongRay` | `FindNavAreaAlongRay` | `0x4a0c50` | `0x4a3630` | Arguments: ( startpos, endpos, ignoreAreaID ) - get nav area from ray |
| `GetAllAreas` | `GetAllAreas` | `0x4a2e90` | `0x4a0ea0` | Arguments: ( table ) - fills a passed in table of all nav areas |
| `GetObstructingEntities` | `GetObstructingEntities` | `0x4a2f80` | `0x4a0ea0` | Arguments: ( table ) - fills a passed in table of all obstructing entities |
| `GetAreasWithAttributes` | `GetAreasWithAttributes` | `0x4a3090` | `0x4a0ed0` | Arguments: ( bits, table ) - fills a passed in table of all nav areas that have the specified attributes |
| `NavAreaBuildPath` | `ScriptNavAreaBuildPath` | `0x4a4cb0` | `0x4a36b0` | Arguments: ( area, area, goalPos, flMaxPathLength, teamID, ignoreNavBlockers ) - returns true if a path exists |
| `NavAreaTravelDistance` | `ScriptNavAreaTravelDistance` | `0x4a4d80` | `0x4a3780` | Arguments: ( area, area, flMaxPathLength ) - compute distance between two areas. Return -1 if can't reach 'endArea' from 'startArea' |
| `GetLadderCount` | `GetLadderCount` | `0x4a0cd0` | `0x4a35d0` | return total number of nav ladders |
| `GetAllLadders` | `GetAllLadders` | `0x4a3190` | `0x4a0ea0` | Arguments: ( table ) - fills a passed in table of all nav ladders |
| `FindLadderAlongRay` | `FindLadderAlongRay` | `0x4a0ce0` | `0x4a3630` | Arguments: ( startpos, endpos, ignoreArea ) - get nav ladder from ray |
| `GetNavAreasFromBuildPath` | `ScriptGetNavAreasFromBuildPath` | `0x4a4e00` | `0x4a3810` | Arguments: ( table ) - Fills the table with areas from a path. Returns whether a path was found |
| `RegisterAvoidanceObstacle` | `ScriptRegisterAvoidanceObstacle` | `0x4a5010` | `0x4a0ea0` | Arguments: ( entity ) - registers avoidance obstacle |
| `UnregisterAvoidanceObstacle` | `ScriptUnregisterAvoidanceObstacle` | `0x4a44b0` | `0x4a0ea0` | Arguments: ( entity ) - unregisters avoidance obstacle |
| `GetNavAreasOverlappingEntityExtent` | `ScriptGetNavAreasOverlappingEntityExtent` | `0x4a5070` | `0x4a0f10` | Arguments: ( entity, table ) - fills passed in table with areas overlapping entity's extent |