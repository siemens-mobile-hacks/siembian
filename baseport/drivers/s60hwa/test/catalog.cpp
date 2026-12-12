#include <e32std.h>
#include <e32debug.h>
#include <f32file.h>

class RHwa : public RBusLogicalChannel {
public:
	TInt Open() {
		_LIT(KLogical, "Hwa");
		_LIT(KPhysical, "Hwa.Omap");
		return DoCreate(KLogical, TVersion(1, 1, 1071), 0, &KPhysical, NULL);
	}
	using RBusLogicalChannel::DoControl;
};

struct TBatch {
	TInt iCount;
	const TDesC* iPath;
	TUint32 iUuids[64][4];
	TInt iTypes[64];
};

struct TLookup {
	TUint32 iUuid[4];
	TInt iType;
	TBuf<256> iPath;
};

static TInt StartNode(RHwa& aChannel, const TUint32* aUuid, TAny*& aNode) {
	RBuf8 definition;
	TInt r = definition.CreateMax(0xbe8);
	if (r != KErrNone)
		return r;
	definition.FillZ();
	Mem::Copy(const_cast<TUint8*>(definition.Ptr()) + 0xbc0, aUuid, 16);
	TUint32 fields[6] = {0, 0, reinterpret_cast<TUint32>(definition.Ptr()), 0, 1, 0};
	TPtrC8 args(reinterpret_cast<const TUint8*>(fields), sizeof(fields));
	if (aChannel.DoControl(4, &args, &aNode) != KErrArgument) {
		definition.Close();
		return 58;
	}
	args.Set(args.Ptr(), 20);
	r = aChannel.DoControl(4, &args, &aNode);
	definition.Close();
	if (r != KErrNone || !aNode)
		return 32;
	TRequestStatus status;
	status = KRequestPending;
	if (aChannel.DoControl(5, aNode, &status) != KErrNone)
		return 33;
	User::WaitForRequest(status);
	if (status != KErrNone)
		return 34;
	status = KRequestPending;
	if (aChannel.DoControl(0x08000007, aNode, &status) != KErrNone)
		return 35;
	User::WaitForRequest(status);
	if (status != KErrNone)
		return 36;
	return KErrNone;
}

static TInt Transfer(RHwa& aChannel, TAny* aNode, TInt aControl, TDes8& aMessage) {
	TRequestStatus status = KRequestPending;
	TAny* args[] = {&status, &aMessage};
	TInt r = aChannel.DoControl(aControl, aNode, args);
	if (r != KErrNone)
		return r;
	User::WaitForRequest(status);
	return status.Int();
}

static TInt CheckEap(RHwa& aChannel, TAny* aNode, TDes8& aBuffer) {
	const TUint16 add[] = {0, 16, 0, 0, 0, 2, 1, 28};
	const TUint16 conflict[] = {0, 3, 0, 0, 0, 1, 28, 0};
	const TUint16 remove[] = {5, 16};
	const TUint16 unsupported[] = {0, 16, 1, 0, 0, 1, 1, 0};
	const TUint16 invalid[] = {0, 16, 0, 0, 0, 2, 1, 29};
	const struct TCommand {
		const TUint16* iData;
		TInt iSize;
		TInt iResult;
	} commands[] = {
		{invalid, sizeof(invalid), KErrArgument},
		{unsupported, sizeof(unsupported), KErrNotSupported},
		{add, sizeof(add), KErrNone},
		{conflict, sizeof(conflict), KErrInUse},
		{remove, sizeof(remove), KErrNone},
		{remove, sizeof(remove), KErrNotFound},
		{conflict, sizeof(conflict), KErrNone}
	};
	for (TUint i = 0; i < sizeof(commands) / sizeof(commands[0]); ++i) {
		const TCommand& command = commands[i];
		aBuffer.Copy(reinterpret_cast<const TUint8*>(command.iData), command.iSize);
		TUint32 address = reinterpret_cast<TUint32>(aBuffer.Ptr());
		TUint32 words[] = {0x20000000, address, TUint32(command.iSize)};
		TBuf8<12> packet;
		packet.Copy(reinterpret_cast<const TUint8*>(words), sizeof(words));
		if (Transfer(aChannel, aNode, 0x08000014, packet) != command.iResult)
			return 59;
		if (command.iResult != KErrNone)
			continue;
		TRequestStatus ready = KRequestPending;
		TAny* listen[] = {&ready, NULL};
		if (aChannel.DoControl(0x08000005, aNode, listen) != KErrNone)
			return 60;
		User::WaitForRequest(ready);
		if (ready != KErrCompletion || Transfer(aChannel, aNode, 0x08000015, packet) != KErrNone)
			return 61;
		const TUint32 expected[] = {0, address, command.iData[0]};
		if (packet != TPtrC8(reinterpret_cast<const TUint8*>(expected), sizeof(expected)))
			return 62;
	}

	TRequestStatus listener = KRequestPending;
	TAny* subscription[] = {&listener, NULL};
	if (aChannel.DoControl(0x08000005, aNode, subscription) != KErrNone)
		return 53;
	const TUint16 query[6] = {0x01d1, 0x2003};
	TPtrC8 message(reinterpret_cast<const TUint8*>(query), sizeof(query));
	TRequestStatus status = KRequestPending;
	TAny* transfer[] = {&status, &message};
	if (aChannel.DoControl(0x08000014, aNode, transfer) != KErrNone)
		return 54;
	User::WaitForRequest(status);
	if (status != KErrNotSupported || listener != KRequestPending)
		return 55;
	status = KRequestPending;
	if (aChannel.DoControl(6, aNode, &status) != KErrNone)
		return 56;
	User::WaitForRequest(status);
	User::WaitForRequest(listener);
	if (status != KErrNone || listener != KErrCancel)
		return 57;
	return aChannel.DoControl(7, aNode);
}

static TInt CheckLoaderClose(RHwa& aLoader, RHwa& aObserver, const TUint32* aUuid) {
	TInt r = aObserver.Open();
	if (r != KErrNone)
		return r;
	TUint32 args[4] = {0};
	r = aObserver.DoControl(0x0400001e, args);
	if (r != KErrNone)
		return r;
	TPckgBuf<TInt> capacity(4096);
	TPtr8 buffer(NULL, 0);
	r = aObserver.DoControl(0x0400000a, &buffer, &capacity);
	if (r != KErrNone)
		return r;
	TAny* node = NULL;
	r = StartNode(aObserver, aUuid, node);
	if (r != KErrNone)
		return r;
	TRequestStatus listener = KRequestPending;
	TAny* subscription[] = {&listener, NULL};
	r = aObserver.DoControl(0x08000005, node, subscription);
	if (r != KErrNone)
		return r;
	aLoader.Close();
	if (listener == KRequestPending) {
		aObserver.Close();
		User::WaitForRequest(listener);
		return 67;
	}
	User::WaitForRequest(listener);
	if (listener != KErrCancel || aObserver.DoControl(7, node) != KErrBadHandle)
		return 68;
	if (aObserver.DoControl(0x0400000d) != KErrNone || aObserver.DoControl(4, NULL, &node) != KErrNotReady)
		return 69;
	return aObserver.DoControl(0x0400000b, &buffer);
}

static TInt CheckNodes(RHwa& aChannel, TAny* aManager) {
	_LIT(KImage, "Z:\\resource\\plugins\\baseimage.dof");
	const TUint32 uuids[4][4] = {
		{0x6130d910, 0x40e41c2b, 0xeb14a494, 0x0e3414b3},
		{0x898fce1d, 0x454f29b6, 0x7f05249e, 0xed92d781},
		{0x66c49975, 0x443be0aa, 0xa811d48d, 0x06b53c49},
		{0x93fa56d0, 0x11d46fe5, 0x600047b7, 0x6fb6bd08}
	};
	TBatch batch;
	Mem::FillZ(&batch, sizeof(batch));
	batch.iPath = &KImage;
	batch.iCount = 4;
	Mem::Copy(batch.iUuids, uuids, sizeof(uuids));
	batch.iTypes[3] = 1;
	TInt r = aChannel.DoControl(0x04000020, &batch, aManager);
	if (r != KErrNone)
		return r;
	RFs fs;
	r = fs.Connect();
	if (r != KErrNone)
		return r;
	RFile file;
	r = file.Open(fs, KImage, EFileRead | EFileShareReadersOnly);
	TInt size = 0;
	if (r == KErrNone)
		r = file.Size(size);
	TUint8* image = fs.IsFileInRom(KImage);
	file.Close();
	fs.Close();
	if (r != KErrNone || !image)
		return r != KErrNone ? r : KErrNotFound;
	--size;
	if (aChannel.DoControl(0x04000002, image, &size) != KErrCorrupt)
		return 30;
	++size;
	r = aChannel.DoControl(0x04000002, image, &size);
	if (r != KErrNone)
		return r;
	TUint32 attributes[23] = {0};
	if (aChannel.DoControl(0x04000003, attributes) != KErrArgument)
		return 63;
	const TUint32 processor[] = {
		0x157c, 0x1586, 0x64, 0x1c000, 0x100000, 0, 3, 1, 15,
		0x80000, 0x11e00000, 0x18000, 1, 0x68000, 1, 0x200000, 0, 0x280000, 0, 0x300000, 0, 0x380000, 0
	};
	Mem::Copy(attributes, processor, sizeof(attributes));
	attributes[22] = 1;
	if (aChannel.DoControl(0x04000003, attributes) != KErrArgument)
		return 64;
	attributes[22] = 0;
	r = aChannel.DoControl(0x04000003, attributes);
	if (r != KErrNone)
		return r;
	TPckgBuf<TInt> capacity(4096);
	TPtr8 buffer(NULL, 0);
	TUint32 sizes[] = {4096, 0};
	TPtrC8 oversized(reinterpret_cast<const TUint8*>(sizes), sizeof(sizes));
	if (aChannel.DoControl(0x0400000a, &buffer, &oversized) != KErrArgument)
		return 65;
	r = aChannel.DoControl(0x0400000a, &buffer, &capacity);
	if (r != KErrNone || buffer.MaxLength() != capacity())
		return 31;
	TAny* node = NULL;
	r = StartNode(aChannel, uuids[0], node);
	if (r != KErrNone)
		return r;
	r = CheckEap(aChannel, node, buffer);
	if (r != KErrNone)
		return r;
	r = StartNode(aChannel, uuids[1], node);
	if (r != KErrNone)
		return r;
	TRequestStatus status;
	TRequestStatus listener;
	listener = KRequestPending;
	TAny* subscription[2] = {&listener, NULL};
	if (aChannel.DoControl(0x08000005, node, subscription) != KErrNone || listener != KRequestPending)
		return 37;
	const TUint16 update[] = {0x01d3, 0, 0x2003, 2, 0x1234, 0x5678};
	TBuf8<13> message;
	message.Copy(reinterpret_cast<const TUint8*>(update), sizeof(update));
	message.Append(0);
	if (Transfer(aChannel, node, 0x08000014, message) != KErrArgument || listener != KRequestPending)
		return 66;
	message.SetLength(sizeof(update));
	TAny* transfer[2] = {&status, &message};
	status = KRequestPending;
	if (aChannel.DoControl(0x08000014, node, transfer) != KErrNone)
		return 38;
	User::WaitForRequest(status);
	User::WaitForRequest(listener);
	if (status != KErrNone || listener != KErrCompletion)
		return 39;
	for (TInt i = 0; i < 2; ++i) {
		status = KRequestPending;
		if (aChannel.DoControl(0x08000015, node, transfer) != KErrNone)
			return 40;
		User::WaitForRequest(status);
		const TUint32* reply = reinterpret_cast<const TUint32*>(message.Ptr());
		if (status != KErrNone || reply[0] != 0x20000000)
			return 41;
		const TUint16* payload = reinterpret_cast<const TUint16*>(reply[1]);
		if (i == 1) {
			const TUint16 expected[] = {0x01d2, 0x2003, 4, 0x1234, 0x5678, 0, 0};
			if (reply[2] != sizeof(expected) || Mem::Compare(reinterpret_cast<const TUint8*>(expected), sizeof(expected),
				reinterpret_cast<const TUint8*>(payload), sizeof(expected)))
				return 42;
			break;
		}
		if (reply[2] != 4 || payload[0] != 0x01d4 || payload[1] != 0)
			return 43;
		const TUint16 query[] = {0x01d1, 0x2003};
		buffer.Copy(reinterpret_cast<const TUint8*>(query), sizeof(query));
		TUint32 envelope[] = {0x20000000, reinterpret_cast<TUint32>(buffer.Ptr()), sizeof(query)};
		message.Copy(reinterpret_cast<const TUint8*>(envelope), sizeof(envelope));
		status = KRequestPending;
		if (aChannel.DoControl(0x08000014, node, transfer) != KErrNone)
			return 44;
		User::WaitForRequest(status);
		listener = KRequestPending;
		if (status != KErrNone || aChannel.DoControl(0x08000005, node, subscription) != KErrNone)
			return 45;
		User::WaitForRequest(listener);
		if (listener != KErrCompletion)
			return 46;
	}
	listener = KRequestPending;
	if (aChannel.DoControl(0x08000005, node, subscription) != KErrNone ||
		aChannel.DoControl(0x08000006, node) != KErrNone)
		return 47;
	User::WaitForRequest(listener);
	if (listener != KErrCancel)
		return 48;
	if (aChannel.DoControl(0x0400000b, &buffer) != KErrNone ||
		aChannel.DoControl(0x0400000b, &buffer) != KErrNotFound)
		return 49;
	listener = KRequestPending;
	if (aChannel.DoControl(0x08000005, node, subscription) != KErrNone)
		return 50;
	RHwa observer;
	r = CheckLoaderClose(aChannel, observer, uuids[1]);
	observer.Close();
	aChannel.Close();
	User::WaitForRequest(listener);
	if (r != KErrNone)
		return r;
	if (listener != KErrCancel)
		return 51;
	r = aChannel.Open();
	if (r != KErrNone || aChannel.DoControl(7, node) != KErrBadHandle)
		return 52;
	return KErrNone;
}

static TInt Check(RHwa& aChannel) {
	TUint32 args[4] = {0, 0, 0, 0};
	TInt r = aChannel.DoControl(0x0400001e, args);
	if (r != KErrNone || !args[1] || args[3] != 2)
		return 1;
	TAny* manager = reinterpret_cast<TAny*>(args[1]);
	_LIT(KPath, "Z:\\resource\\plugins\\\x03a9.dof");
	TBatch batch;
	Mem::FillZ(&batch, sizeof(batch));
	batch.iPath = &KPath;
	batch.iCount = 2;
	batch.iUuids[0][0] = 0x1234;
	batch.iUuids[1][0] = 0x1234;
	batch.iTypes[1] = 6;
	if (aChannel.DoControl(0x04000020, &batch, manager) != KErrArgument)
		return 2;
	TLookup query;
	Mem::FillZ(query.iUuid, sizeof(query.iUuid));
	query.iUuid[0] = 0x1234;
	query.iType = 0;
	if (aChannel.DoControl(0x0400001f, &query, manager) != KErrArgument)
		return 3;
	batch.iTypes[1] = 0;
	if (aChannel.DoControl(0x04000020, &batch, manager) != KErrAlreadyExists)
		return 4;
	batch.iCount = 1;
	if (aChannel.DoControl(0x04000021, &batch, manager) != KErrInUse)
		return 5;
	if (aChannel.DoControl(0x0400001f, &query, manager) != KErrNone || query.iPath != KPath)
		return 6;
	batch.iCount = 2;
	if (aChannel.DoControl(0x04000021, &batch, manager) != KErrArgument)
		return 7;
	if (aChannel.DoControl(0x0400001f, &query, manager) != KErrNone)
		return 8;
	batch.iCount = 1;
	batch.iTypes[0] = 1;
	_LIT(KProcessorPath, "Z:\\resource\\processor.dof");
	batch.iPath = &KProcessorPath;
	if (aChannel.DoControl(0x04000020, &batch, manager) != KErrNone)
		return 13;
	query.iType = 1;
	if (aChannel.DoControl(0x0400001f, &query, manager) != KErrNone || query.iPath != KProcessorPath)
		return 14;
	query.iType = 0;
	if (aChannel.DoControl(0x0400001f, &query, manager) != KErrNone || query.iPath != KPath)
		return 15;
	RHwa observer;
	r = observer.Open();
	if (r != KErrNone)
		return r;
	TUint32 observerArgs[4] = {0, 0, 0, 0};
	r = observer.DoControl(0x0400001e, observerArgs);
	if (r == KErrNone)
		r = observer.DoControl(0x0400001f, &query, reinterpret_cast<TAny*>(observerArgs[1]));
	observer.Close();
	if (r != KErrNone || query.iPath != KPath)
		return 16;
	if (aChannel.DoControl(0x0400001f, &query, manager) != KErrNone)
		return 17;
	if (aChannel.DoControl(0x0400000d) != KErrNone)
		return 18;
	TUint32 image[14] = {0};
	TInt size = sizeof(image) - 1;
	if (aChannel.DoControl(0x04000002, image, &size) != KErrCorrupt)
		return 19;
	++size;
	if (aChannel.DoControl(0x04000002, image, &size) != KErrCorrupt)
		return 20;
	if (aChannel.DoControl(0x04000003) != KErrNotReady)
		return 21;
	if (aChannel.DoControl(0x04000023, manager) != KErrNone)
		return 9;
	if (aChannel.DoControl(0x0400001f, &query, manager) != KErrArgument)
		return 10;
	r = CheckNodes(aChannel, manager);
	if (r != KErrNone)
		return r;
	if (aChannel.DoControl(0x04000001) != KErrNone)
		return 11;
	if (aChannel.DoControl(0x0400001f, &query, manager) != KErrBadHandle)
		return 12;
	return KErrNone;
}

GLDEF_C TInt E32Main() {
	TInt r = User::LoadPhysicalDevice(_L("ehwaomap"));
	if (r == KErrAlreadyExists)
		r = KErrNone;
	if (r == KErrNone)
		r = User::LoadLogicalDevice(_L("ehwa"));
	RHwa channel;
	if (r == KErrNone || r == KErrAlreadyExists)
		r = channel.Open();
	if (r == KErrNone)
		r = Check(channel);
	channel.Close();
	RDebug::Print(_L("Hwa catalog regression result %d"), r);
	return r;
}
