#include "Combat/Element/FCElementStackContainer.h"
#include "Combat/Element/FCElementComponent.h"

void FFCElementStackItem::PostReplicatedAdd(const FFCElementStackContainer& InArraySerializer)
{
	if (InArraySerializer.OwnerComponent)
	{
		InArraySerializer.OwnerComponent->NotifyStackItemAdded(ElementTag);
	}
}

void FFCElementStackItem::PostReplicatedChange(const FFCElementStackContainer& InArraySerializer)
{
	// Full stack array broadcast is handled once per replication bunch in UFCElementComponent::OnRep_StackContainer
}

void FFCElementStackItem::PreReplicatedRemove(const FFCElementStackContainer& InArraySerializer)
{
	if (InArraySerializer.OwnerComponent)
	{
		InArraySerializer.OwnerComponent->NotifyStackItemRemoved(ElementTag);
	}
}
