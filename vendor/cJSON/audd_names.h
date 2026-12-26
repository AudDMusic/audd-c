/* audd_names.h - the SDK's copy of cJSON has names of its own, so a program can link
 * another cJSON, of any version, next to the SDK. cJSON.h includes this file; it
 * has every function that cJSON.h declares. */
#ifndef AUDD_CJSON_NAMES_H
#define AUDD_CJSON_NAMES_H

#define cJSON_Version                           audd_cJSON_Version
#define cJSON_InitHooks                         audd_cJSON_InitHooks
#define cJSON_Parse                             audd_cJSON_Parse
#define cJSON_ParseWithLength                   audd_cJSON_ParseWithLength
#define cJSON_ParseWithOpts                     audd_cJSON_ParseWithOpts
#define cJSON_ParseWithLengthOpts               audd_cJSON_ParseWithLengthOpts
#define cJSON_Print                             audd_cJSON_Print
#define cJSON_PrintUnformatted                  audd_cJSON_PrintUnformatted
#define cJSON_PrintBuffered                     audd_cJSON_PrintBuffered
#define cJSON_PrintPreallocated                 audd_cJSON_PrintPreallocated
#define cJSON_Delete                            audd_cJSON_Delete
#define cJSON_GetArraySize                      audd_cJSON_GetArraySize
#define cJSON_GetArrayItem                      audd_cJSON_GetArrayItem
#define cJSON_GetObjectItem                     audd_cJSON_GetObjectItem
#define cJSON_GetObjectItemCaseSensitive        audd_cJSON_GetObjectItemCaseSensitive
#define cJSON_HasObjectItem                     audd_cJSON_HasObjectItem
#define cJSON_GetErrorPtr                       audd_cJSON_GetErrorPtr
#define cJSON_GetStringValue                    audd_cJSON_GetStringValue
#define cJSON_GetNumberValue                    audd_cJSON_GetNumberValue
#define cJSON_IsInvalid                         audd_cJSON_IsInvalid
#define cJSON_IsFalse                           audd_cJSON_IsFalse
#define cJSON_IsTrue                            audd_cJSON_IsTrue
#define cJSON_IsBool                            audd_cJSON_IsBool
#define cJSON_IsNull                            audd_cJSON_IsNull
#define cJSON_IsNumber                          audd_cJSON_IsNumber
#define cJSON_IsString                          audd_cJSON_IsString
#define cJSON_IsArray                           audd_cJSON_IsArray
#define cJSON_IsObject                          audd_cJSON_IsObject
#define cJSON_IsRaw                             audd_cJSON_IsRaw
#define cJSON_CreateNull                        audd_cJSON_CreateNull
#define cJSON_CreateTrue                        audd_cJSON_CreateTrue
#define cJSON_CreateFalse                       audd_cJSON_CreateFalse
#define cJSON_CreateBool                        audd_cJSON_CreateBool
#define cJSON_CreateNumber                      audd_cJSON_CreateNumber
#define cJSON_CreateString                      audd_cJSON_CreateString
#define cJSON_CreateRaw                         audd_cJSON_CreateRaw
#define cJSON_CreateArray                       audd_cJSON_CreateArray
#define cJSON_CreateObject                      audd_cJSON_CreateObject
#define cJSON_CreateStringReference             audd_cJSON_CreateStringReference
#define cJSON_CreateObjectReference             audd_cJSON_CreateObjectReference
#define cJSON_CreateArrayReference              audd_cJSON_CreateArrayReference
#define cJSON_CreateIntArray                    audd_cJSON_CreateIntArray
#define cJSON_CreateFloatArray                  audd_cJSON_CreateFloatArray
#define cJSON_CreateDoubleArray                 audd_cJSON_CreateDoubleArray
#define cJSON_CreateStringArray                 audd_cJSON_CreateStringArray
#define cJSON_AddItemToArray                    audd_cJSON_AddItemToArray
#define cJSON_AddItemToObject                   audd_cJSON_AddItemToObject
#define cJSON_AddItemToObjectCS                 audd_cJSON_AddItemToObjectCS
#define cJSON_AddItemReferenceToArray           audd_cJSON_AddItemReferenceToArray
#define cJSON_AddItemReferenceToObject          audd_cJSON_AddItemReferenceToObject
#define cJSON_DetachItemViaPointer              audd_cJSON_DetachItemViaPointer
#define cJSON_DetachItemFromArray               audd_cJSON_DetachItemFromArray
#define cJSON_DeleteItemFromArray               audd_cJSON_DeleteItemFromArray
#define cJSON_DetachItemFromObject              audd_cJSON_DetachItemFromObject
#define cJSON_DetachItemFromObjectCaseSensitive audd_cJSON_DetachItemFromObjectCaseSensitive
#define cJSON_DeleteItemFromObject              audd_cJSON_DeleteItemFromObject
#define cJSON_DeleteItemFromObjectCaseSensitive audd_cJSON_DeleteItemFromObjectCaseSensitive
#define cJSON_InsertItemInArray                 audd_cJSON_InsertItemInArray
#define cJSON_ReplaceItemViaPointer             audd_cJSON_ReplaceItemViaPointer
#define cJSON_ReplaceItemInArray                audd_cJSON_ReplaceItemInArray
#define cJSON_ReplaceItemInObject               audd_cJSON_ReplaceItemInObject
#define cJSON_ReplaceItemInObjectCaseSensitive  audd_cJSON_ReplaceItemInObjectCaseSensitive
#define cJSON_Duplicate                         audd_cJSON_Duplicate
#define cJSON_Compare                           audd_cJSON_Compare
#define cJSON_Minify                            audd_cJSON_Minify
#define cJSON_AddNullToObject                   audd_cJSON_AddNullToObject
#define cJSON_AddTrueToObject                   audd_cJSON_AddTrueToObject
#define cJSON_AddFalseToObject                  audd_cJSON_AddFalseToObject
#define cJSON_AddBoolToObject                   audd_cJSON_AddBoolToObject
#define cJSON_AddNumberToObject                 audd_cJSON_AddNumberToObject
#define cJSON_AddStringToObject                 audd_cJSON_AddStringToObject
#define cJSON_AddRawToObject                    audd_cJSON_AddRawToObject
#define cJSON_AddObjectToObject                 audd_cJSON_AddObjectToObject
#define cJSON_AddArrayToObject                  audd_cJSON_AddArrayToObject
#define cJSON_SetNumberHelper                   audd_cJSON_SetNumberHelper
#define cJSON_SetValuestring                    audd_cJSON_SetValuestring
#define cJSON_malloc                            audd_cJSON_malloc
#define cJSON_free                              audd_cJSON_free

#endif
