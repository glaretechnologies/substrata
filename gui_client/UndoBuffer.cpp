/*=====================================================================
UndoBuffer.cpp
--------------
Copyright Glare Technologies Limited 2021 -
=====================================================================*/
#include "UndoBuffer.h"


#include <ConPrint.h>
#include <StringUtils.h>
#include <Clock.h>
#include <Lock.h>
#include <BufferOutStream.h>
#include <BufferInStream.h>
#include <ContainerUtils.h>
#include <HashSet.h>


UndoBuffer::UndoBuffer()
:	index(0)
{
}


UndoBuffer::~UndoBuffer()
{
}


static void serialiseObject(const WorldObject& ob, glare::AllocatorVector<unsigned char, 16>& buf_out)
{
	BufferOutStream temp_buf;
	ob.writeToStream(temp_buf);
	buf_out = temp_buf.buf;
}


static WorldObjectRef deserialiseObject(const glare::AllocatorVector<unsigned char, 16>& buf)
{
	BufferInStream stream;
	stream.buf.resize(buf.size());
	for(size_t z=0; z<buf.size(); ++z)
		stream.buf[z] = buf[z];

	WorldObjectRef ob = new WorldObject();
	readWorldObjectFromStream(stream, *ob);
	return ob;
}


void UndoBuffer::startWorldObjectEdit(const WorldObject& ob)
{
	//conPrint("UndoBuffer::startWorldObjectEdit()");

	current_edit.obs.resize(1);
	current_edit.obs[0].ob_uid = ob.uid;
	serialiseObject(ob, current_edit.obs[0].start);
}


void UndoBuffer::finishWorldObjectEdit(const WorldObject& ob)
{
	//conPrint("UndoBuffer::finishWorldObjectEdit()");

	if((current_edit.obs.size() != 1) || (current_edit.obs[0].ob_uid != ob.uid))
		return; // No edit was started for this object.

	serialiseObject(ob, current_edit.obs[0].end);

	pushCurrentEdit();
}


void UndoBuffer::startWorldObjectsEdit(const HashSet<WorldObjectRef, WorldObjectRefHash>& obs)
{
	current_edit.obs.resize(obs.size());
	size_t i = 0;
	for(auto it = obs.begin(); it != obs.end(); ++it)
	{
		const WorldObject* ob = it->ptr();
		current_edit.obs[i].ob_uid = ob->uid;
		serialiseObject(*ob, current_edit.obs[i].start);
		i++;
	}
}


void UndoBuffer::finishWorldObjectsEdit(const HashSet<WorldObjectRef, WorldObjectRefHash>& obs)
{
	// Set the end state of each object that the edit was started for, and remove any that aren't in obs.
	size_t num_finished = 0;
	for(size_t i=0; i<current_edit.obs.size(); ++i)
	{
		for(auto it = obs.begin(); it != obs.end(); ++it)
		{
			const WorldObject* ob = it->ptr();
			if(ob->uid == current_edit.obs[i].ob_uid)
			{
				serialiseObject(*ob, current_edit.obs[i].end);
				if(num_finished != i)
					current_edit.obs[num_finished] = current_edit.obs[i];
				num_finished++;
				break;
			}
		}
	}
	current_edit.obs.resize(num_finished);

	if(!current_edit.obs.empty())
		pushCurrentEdit();
}


void UndoBuffer::pushCurrentEdit()
{
	// Trim any chunks >= index.
	// This is effectively trimming of a dead branch of the undo tree.
	chunks.resize(index);

	//conPrint("Pushed edit " + toString(index));
	chunks.push_back(current_edit);
	index++;

	current_edit.obs.clear();
}


void UndoBuffer::replaceFinishWorldObjectEdit(const WorldObject& ob)
{
	//conPrint("UndoBuffer::replaceFinishWorldObjectEdit()");

	const int index_to_replace = index - 1;

	if(index_to_replace < 0 || index_to_replace >= (int)chunks.size())
		return;

	//conPrint("replacing edit " + toString(index_to_replace) + " end");
	std::vector<UndoBufferObjectState>& edit_obs = chunks[index_to_replace].obs;
	for(size_t i=0; i<edit_obs.size(); ++i)
		if(edit_obs[i].ob_uid == ob.uid)
			serialiseObject(ob, edit_obs[i].end);
}


void UndoBuffer::getUndoWorldObjects(std::vector<WorldObjectRef>& obs_out)
{
	//conPrint("UndoBuffer::getUndoWorldObjects()");

	obs_out.clear();

	if(chunks.empty() || index == 0)
	{
		//conPrint("nothing to undo to");
		return;
	}

	const int chunk_to_pop = index - 1;

	//conPrint("Undoing edit " + toString(chunk_to_pop));

	index--;

	const std::vector<UndoBufferObjectState>& edit_obs = chunks[chunk_to_pop].obs;
	for(size_t i=0; i<edit_obs.size(); ++i)
		obs_out.push_back(deserialiseObject(edit_obs[i].start));
}


void UndoBuffer::getRedoWorldObjects(std::vector<WorldObjectRef>& obs_out)
{
	obs_out.clear();

	if(index >= (int)chunks.size())
		return;

	const int chunk_to_pop = index;

	index++;

	const std::vector<UndoBufferObjectState>& edit_obs = chunks[chunk_to_pop].obs;
	for(size_t i=0; i<edit_obs.size(); ++i)
		obs_out.push_back(deserialiseObject(edit_obs[i].end));
}
