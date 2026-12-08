// Copyright (c) 2025-2026 Advanced Micro Devices, Inc. All Rights Reserved.

#include "TrainingUtils/GymConnectorManager.h"
#include "GymConnectors/AbstractGymConnector.h"
#include "Environment/EnvironmentInterface.h"
#include "Engine/World.h"
#include "LogScholaTraining.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"

// Sets default values
AGymConnectorManager::AGymConnectorManager()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.bStartWithTickEnabled = true;
}

// Called when the game starts or when spawned
void AGymConnectorManager::BeginPlay()
{
	Super::BeginPlay();

	// -ScholaGymConnector=<ClassName|/Script/Module.ClassName> swaps the map's connector without editing
	// the map, e.g. RLToolsGymConnector to train in-engine instead of over gRPC.
	FString ConnectorClassName;
	if (FParse::Value(FCommandLine::Get(), TEXT("ScholaGymConnector="), ConnectorClassName))
	{
		UClass* ConnectorClass = FindFirstObject<UClass>(*ConnectorClassName, EFindFirstObjectOptions::None);
		if (!ConnectorClass && ConnectorClassName.StartsWith(TEXT("U"))) ConnectorClass = FindFirstObject<UClass>(*ConnectorClassName.RightChop(1), EFindFirstObjectOptions::None);
		if (!ConnectorClass) ConnectorClass = LoadClass<UAbstractGymConnector>(nullptr, *ConnectorClassName);
		if (ConnectorClass && ConnectorClass->IsChildOf(UAbstractGymConnector::StaticClass()) && !ConnectorClass->HasAnyClassFlags(CLASS_Abstract))
		{
			Connector = NewObject<UAbstractGymConnector>(this, ConnectorClass);
			UE_LOG(LogScholaTraining, Log, TEXT("AGymConnectorManager: using %s from the command line."), *ConnectorClass->GetName());
		}
		else
		{
			UE_LOG(LogScholaTraining, Error, TEXT("AGymConnectorManager: -ScholaGymConnector=%s is not a concrete gym connector class."), *ConnectorClassName);
		}
	}

	if (Connector)
	{
		TArray<TScriptInterface<IBaseScholaEnvironment>> Environments;
		Connector->CollectEnvironments(Environments);
		Connector->Init(Environments);
	}
}

// Called every frame
void AGymConnectorManager::Tick(float DeltaTime)
{
	Super::Tick(DeltaTime);
	if (Connector)
	{
		Connector->Step();
	}
}