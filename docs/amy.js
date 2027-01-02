var amyModule=(()=>{var _scriptName=globalThis.document?.currentScript?.src;return async function(moduleArg={}){var moduleRtn;var Module=moduleArg;var ENVIRONMENT_IS_WASM_WORKER=globalThis.name=="em-ww";var ENVIRONMENT_IS_AUDIO_WORKLET=!!globalThis.AudioWorkletGlobalScope;if(ENVIRONMENT_IS_AUDIO_WORKLET)ENVIRONMENT_IS_WASM_WORKER=true;var ENVIRONMENT_IS_WEB=!!globalThis.window;var ENVIRONMENT_IS_WORKER=!!globalThis.WorkerGlobalScope;var ENVIRONMENT_IS_NODE=globalThis.process?.versions?.node&&globalThis.process?.type!="renderer";if(ENVIRONMENT_IS_NODE){var worker_threads=require("worker_threads");global.Worker=worker_threads.Worker;ENVIRONMENT_IS_WORKER=!worker_threads.isMainThread;ENVIRONMENT_IS_WASM_WORKER=ENVIRONMENT_IS_WORKER&&worker_threads["workerData"]=="em-ww"}var arguments_=[];var thisProgram="./this.program";var quit_=(status,toThrow)=>{throw toThrow};if(typeof __filename!="undefined"){_scriptName=__filename}else if(ENVIRONMENT_IS_WORKER){_scriptName=self.location.href}var scriptDirectory="";function locateFile(path){if(Module["locateFile"]){return Module["locateFile"](path,scriptDirectory)}return scriptDirectory+path}var readAsync,readBinary;if(ENVIRONMENT_IS_NODE){var fs=require("fs");scriptDirectory=__dirname+"/";readBinary=filename=>{filename=isFileURI(filename)?new URL(filename):filename;var ret=fs.readFileSync(filename);return ret};readAsync=async(filename,binary=true)=>{filename=isFileURI(filename)?new URL(filename):filename;var ret=fs.readFileSync(filename,binary?undefined:"utf8");return ret};if(process.argv.length>1){thisProgram=process.argv[1].replace(/\\/g,"/")}arguments_=process.argv.slice(2);quit_=(status,toThrow)=>{process.exitCode=status;throw toThrow}}else if(ENVIRONMENT_IS_WEB||ENVIRONMENT_IS_WORKER){try{scriptDirectory=new URL(".",_scriptName).href}catch{}{if(ENVIRONMENT_IS_WORKER){readBinary=url=>{var xhr=new XMLHttpRequest;xhr.open("GET",url,false);xhr.responseType="arraybuffer";xhr.send(null);return new Uint8Array(xhr.response)}}readAsync=async url=>{if(isFileURI(url)){return new Promise((resolve,reject)=>{var xhr=new XMLHttpRequest;xhr.open("GET",url,true);xhr.responseType="arraybuffer";xhr.onload=()=>{if(xhr.status==200||xhr.status==0&&xhr.response){resolve(xhr.response);return}reject(xhr.status)};xhr.onerror=reject;xhr.send(null)})}var response=await fetch(url,{credentials:"same-origin"});if(response.ok){return response.arrayBuffer()}throw new Error(response.status+" : "+response.url)}}}else{}var defaultPrint=console.log.bind(console);var defaultPrintErr=console.error.bind(console);if(ENVIRONMENT_IS_NODE){var utils=require("util");var stringify=a=>typeof a=="object"?utils.inspect(a):a;defaultPrint=(...args)=>fs.writeSync(1,args.map(stringify).join(" ")+"\n");defaultPrintErr=(...args)=>fs.writeSync(2,args.map(stringify).join(" ")+"\n")}var out=defaultPrint;var err=defaultPrintErr;var wasmBinary;var wasmModule;var ABORT=false;var EXITSTATUS;var isFileURI=filename=>filename.startsWith("file://");function growMemViews(){if(wasmMemory.buffer!=HEAP8.buffer){updateMemoryViews()}}var readyPromiseResolve,readyPromiseReject;if(ENVIRONMENT_IS_NODE&&ENVIRONMENT_IS_WASM_WORKER){var parentPort=worker_threads["parentPort"];parentPort.on("message",msg=>global.onmessage?.({data:msg}));Object.assign(globalThis,{self:global,postMessage:msg=>parentPort["postMessage"](msg)});process.on("uncaughtException",err=>{postMessage({cmd:"uncaughtException",error:err});process.exit(1)})}var wwParams;function startWasmWorker(props){wwParams=props;wasmMemory=props.wasmMemory;updateMemoryViews();wasmModule=props.wasm;createWasm();run();props.wasm=props.memMemory=0}if(ENVIRONMENT_IS_WASM_WORKER&&!ENVIRONMENT_IS_AUDIO_WORKLET){if(ENVIRONMENT_IS_NODE){var wrappedHandlers=new WeakMap;globalThis.onmessage=null;function wrapMsgHandler(h){var f=wrappedHandlers.get(h);if(!f){f=msg=>h({data:msg});wrappedHandlers.set(h,f)}return f}Object.assign(globalThis,{addEventListener:(name,handler)=>parentPort["on"](name,wrapMsgHandler(handler)),removeEventListener:(name,handler)=>parentPort["off"](name,wrapMsgHandler(handler))})}onmessage=d=>{onmessage=null;startWasmWorker(d.data)}}if(ENVIRONMENT_IS_AUDIO_WORKLET){function createWasmAudioWorkletProcessor(audioParams){class WasmAudioWorkletProcessor extends AudioWorkletProcessor{constructor(args){super();let opts=args.processorOptions;this.callback=(a1,a2,a3,a4,a5,a6,a7)=>dynCall_iiiiiiii(opts.callback,a1,a2,a3,a4,a5,a6,a7);this.userData=opts.userData;this.samplesPerChannel=opts.samplesPerChannel;this.bytesPerChannel=this.samplesPerChannel*4;this.outputViews=new Array(Math.min((wwParams.stackSize-16)/this.bytesPerChannel|0,64));this.createOutputViews()}createOutputViews(){var oldStackPtr=stackSave();var viewDataIdx=stackAlloc(this.outputViews.length*this.bytesPerChannel)>>2;for(var n=this.outputViews.length-1;n>=0;n--){this.outputViews[n]=(growMemViews(),HEAPF32).subarray(viewDataIdx,viewDataIdx+=this.samplesPerChannel)}stackRestore(oldStackPtr)}static get parameterDescriptors(){return audioParams}process(inputList,outputList,parameters){if((growMemViews(),HEAPF32).buffer!=this.outputViews[0].buffer){this.createOutputViews()}var numInputs=inputList.length;var numOutputs=outputList.length;var entry;var subentry;var stackMemoryStruct=(numInputs+numOutputs)*12;var stackMemoryData=0;for(entry of inputList){stackMemoryData+=entry.length}stackMemoryData*=this.bytesPerChannel;var outputViewsNeeded=0;for(entry of outputList){outputViewsNeeded+=entry.length}stackMemoryData+=outputViewsNeeded*this.bytesPerChannel;var numParams=0;for(entry in parameters){++numParams;stackMemoryStruct+=8;stackMemoryData+=parameters[entry].byteLength}var oldStackPtr=stackSave();var stackMemoryAligned=stackMemoryStruct+stackMemoryData+15&~15;var structPtr=stackAlloc(stackMemoryAligned);var dataPtr=structPtr+(stackMemoryAligned-stackMemoryData);var inputsPtr=structPtr;for(entry of inputList){(growMemViews(),HEAPU32)[structPtr>>2]=entry.length;(growMemViews(),HEAPU32)[structPtr+4>>2]=this.samplesPerChannel;(growMemViews(),HEAPU32)[structPtr+8>>2]=dataPtr;structPtr+=12;for(subentry of entry){(growMemViews(),HEAPF32).set(subentry,dataPtr>>2);dataPtr+=this.bytesPerChannel}}var paramsPtr=structPtr;for(entry=0;subentry=parameters[entry++];){(growMemViews(),HEAPU32)[structPtr>>2]=subentry.length;(growMemViews(),HEAPU32)[structPtr+4>>2]=dataPtr;structPtr+=8;(growMemViews(),HEAPF32).set(subentry,dataPtr>>2);dataPtr+=subentry.length*4}var outputsPtr=structPtr;for(entry of outputList){(growMemViews(),HEAPU32)[structPtr>>2]=entry.length;(growMemViews(),HEAPU32)[structPtr+4>>2]=this.samplesPerChannel;(growMemViews(),HEAPU32)[structPtr+8>>2]=dataPtr;structPtr+=12;dataPtr+=this.bytesPerChannel*entry.length}var didProduceAudio=this.callback(numInputs,inputsPtr,numOutputs,outputsPtr,numParams,paramsPtr,this.userData);if(didProduceAudio){for(entry of outputList){for(subentry of entry){subentry.set(this.outputViews[--outputViewsNeeded])}}}stackRestore(oldStackPtr);return!!didProduceAudio}}return WasmAudioWorkletProcessor}var port=globalThis.port||{};class BootstrapMessages extends AudioWorkletProcessor{constructor(arg){super();startWasmWorker(arg.processorOptions);if(!(port instanceof MessagePort)){this.port.onmessage=port.onmessage;port=this.port}}process(){}}registerProcessor("em-bootstrap",BootstrapMessages);port.onmessage=async msg=>{let d=msg.data;if(d["_boot"]){startWasmWorker(d)}else if(d["_wpn"]){registerProcessor(d["_wpn"],createWasmAudioWorkletProcessor(d.audioParams));port.postMessage({_wsc:d.callback,args:[d.contextHandle,1,d.userData]})}else if(d["_wsc"]){getWasmTableEntry(d["_wsc"])(...d.args)}}}var HEAP8,HEAPU8,HEAP16,HEAPU16,HEAP32,HEAPU32,HEAPF32,HEAPF64;var HEAP64,HEAPU64;var runtimeInitialized=false;function updateMemoryViews(){var b=wasmMemory.buffer;HEAP8=new Int8Array(b);HEAP16=new Int16Array(b);Module["HEAPU8"]=HEAPU8=new Uint8Array(b);HEAPU16=new Uint16Array(b);HEAP32=new Int32Array(b);HEAPU32=new Uint32Array(b);HEAPF32=new Float32Array(b);HEAPF64=new Float64Array(b);HEAP64=new BigInt64Array(b);HEAPU64=new BigUint64Array(b)}function initMemory(){if(ENVIRONMENT_IS_WASM_WORKER){return}if(Module["wasmMemory"]){wasmMemory=Module["wasmMemory"]}else{var INITIAL_MEMORY=Module["INITIAL_MEMORY"]||134217728;wasmMemory=new WebAssembly.Memory({initial:INITIAL_MEMORY/65536,maximum:32768,shared:true})}updateMemoryViews()}function preRun(){if(Module["preRun"]){if(typeof Module["preRun"]=="function")Module["preRun"]=[Module["preRun"]];while(Module["preRun"].length){addOnPreRun(Module["preRun"].shift())}}callRuntimeCallbacks(onPreRuns)}function initRuntime(){runtimeInitialized=true;if(ENVIRONMENT_IS_WASM_WORKER)return _wasmWorkerInitializeRuntime();wasmExports["D"]()}function postRun(){if(ENVIRONMENT_IS_WASM_WORKER){return}if(Module["postRun"]){if(typeof Module["postRun"]=="function")Module["postRun"]=[Module["postRun"]];while(Module["postRun"].length){addOnPostRun(Module["postRun"].shift())}}callRuntimeCallbacks(onPostRuns)}function abort(what){Module["onAbort"]?.(what);what="Aborted("+what+")";err(what);ABORT=true;what+=". Build with -sASSERTIONS for more info.";var e=new WebAssembly.RuntimeError(what);readyPromiseReject?.(e);throw e}var wasmBinaryFile;function findWasmBinary(){return locateFile("amy.wasm")}function getBinarySync(file){if(file==wasmBinaryFile&&wasmBinary){return new Uint8Array(wasmBinary)}if(readBinary){return readBinary(file)}throw"both async and sync fetching of the wasm failed"}async function getWasmBinary(binaryFile){if(!wasmBinary){try{var response=await readAsync(binaryFile);return new Uint8Array(response)}catch{}}return getBinarySync(binaryFile)}async function instantiateArrayBuffer(binaryFile,imports){try{var binary=await getWasmBinary(binaryFile);var instance=await WebAssembly.instantiate(binary,imports);return instance}catch(reason){err(`failed to asynchronously prepare wasm: ${reason}`);abort(reason)}}async function instantiateAsync(binary,binaryFile,imports){if(!binary&&!isFileURI(binaryFile)&&!ENVIRONMENT_IS_NODE){try{var response=fetch(binaryFile,{credentials:"same-origin"});var instantiationResult=await WebAssembly.instantiateStreaming(response,imports);return instantiationResult}catch(reason){err(`wasm streaming compile failed: ${reason}`);err("falling back to ArrayBuffer instantiation")}}return instantiateArrayBuffer(binaryFile,imports)}function getWasmImports(){assignWasmImports();var imports={a:wasmImports};return imports}async function createWasm(){function receiveInstance(instance,module){wasmExports=instance.exports;wasmExports=Asyncify.instrumentWasmExports(wasmExports);assignWasmExports(wasmExports);wasmModule=module;return wasmExports}function receiveInstantiationResult(result){return receiveInstance(result["instance"],result["module"])}var info=getWasmImports();if(Module["instantiateWasm"]){return new Promise((resolve,reject)=>{Module["instantiateWasm"](info,(inst,mod)=>{resolve(receiveInstance(inst,mod))})})}if(ENVIRONMENT_IS_WASM_WORKER){var instance=new WebAssembly.Instance(wasmModule,getWasmImports());return receiveInstance(instance,wasmModule)}wasmBinaryFile??=findWasmBinary();var result=await instantiateAsync(wasmBinary,wasmBinaryFile,info);var exports=receiveInstantiationResult(result);return exports}class ExitStatus{name="ExitStatus";constructor(status){this.message=`Program terminated with exit(${status})`;this.status=status}}var _wasmWorkerDelayedMessageQueue=[];var handleException=e=>{if(e instanceof ExitStatus||e=="unwind"){return EXITSTATUS}quit_(1,e)};var runtimeKeepaliveCounter=0;var keepRuntimeAlive=()=>noExitRuntime||runtimeKeepaliveCounter>0;var _proc_exit=code=>{EXITSTATUS=code;if(!keepRuntimeAlive()){Module["onExit"]?.(code);ABORT=true}quit_(code,new ExitStatus(code))};var exitJS=(status,implicit)=>{EXITSTATUS=status;_proc_exit(status)};var _exit=exitJS;var maybeExit=()=>{if(!keepRuntimeAlive()){try{_exit(EXITSTATUS)}catch(e){handleException(e)}}};var callUserCallback=func=>{if(ABORT){return}try{func();maybeExit()}catch(e){handleException(e)}};var wasmTableMirror=[];var getWasmTableEntry=funcPtr=>{var func=wasmTableMirror[funcPtr];if(!func){wasmTableMirror[funcPtr]=func=wasmTable.get(funcPtr)}return func};var _wasmWorkerRunPostMessage=e=>{let data=e.data;let wasmCall=data["_wsc"];wasmCall&&callUserCallback(()=>getWasmTableEntry(wasmCall)(...data["x"]))};var _wasmWorkerAppendToQueue=e=>{_wasmWorkerDelayedMessageQueue.push(e)};var _wasmWorkerInitializeRuntime=()=>{noExitRuntime=1;__emscripten_wasm_worker_initialize(wwParams.stackLowestAddress,wwParams.stackSize);__embind_initialize_bindings();if(!ENVIRONMENT_IS_AUDIO_WORKLET){removeEventListener("message",_wasmWorkerAppendToQueue);_wasmWorkerDelayedMessageQueue=_wasmWorkerDelayedMessageQueue.forEach(_wasmWorkerRunPostMessage);addEventListener("message",_wasmWorkerRunPostMessage)}};var callRuntimeCallbacks=callbacks=>{while(callbacks.length>0){callbacks.shift()(Module)}};var onPostRuns=[];var addOnPostRun=cb=>onPostRuns.push(cb);var onPreRuns=[];var addOnPreRun=cb=>onPreRuns.push(cb);var dynCalls={};var noExitRuntime=true;var stackRestore=val=>__emscripten_stack_restore(val);var stackSave=()=>_emscripten_stack_get_current();var wasmMemory;var UTF8Decoder=globalThis.TextDecoder&&new TextDecoder;var findStringEnd=(heapOrArray,idx,maxBytesToRead,ignoreNul)=>{var maxIdx=idx+maxBytesToRead;if(ignoreNul)return maxIdx;while(heapOrArray[idx]&&!(idx>=maxIdx))++idx;return idx};var UTF8ArrayToString=(heapOrArray,idx=0,maxBytesToRead,ignoreNul)=>{var endPtr=findStringEnd(heapOrArray,idx,maxBytesToRead,ignoreNul);if(endPtr-idx>16&&heapOrArray.buffer&&UTF8Decoder){return UTF8Decoder.decode(heapOrArray.buffer instanceof ArrayBuffer?heapOrArray.subarray(idx,endPtr):heapOrArray.slice(idx,endPtr))}var str="";while(idx<endPtr){var u0=heapOrArray[idx++];if(!(u0&128)){str+=String.fromCharCode(u0);continue}var u1=heapOrArray[idx++]&63;if((u0&224)==192){str+=String.fromCharCode((u0&31)<<6|u1);continue}var u2=heapOrArray[idx++]&63;if((u0&240)==224){u0=(u0&15)<<12|u1<<6|u2}else{u0=(u0&7)<<18|u1<<12|u2<<6|heapOrArray[idx++]&63}if(u0<65536){str+=String.fromCharCode(u0)}else{var ch=u0-65536;str+=String.fromCharCode(55296|ch>>10,56320|ch&1023)}}return str};var UTF8ToString=(ptr,maxBytesToRead,ignoreNul)=>ptr?UTF8ArrayToString((growMemViews(),HEAPU8),ptr,maxBytesToRead,ignoreNul):"";var ___assert_fail=(condition,filename,line,func)=>abort(`Assertion failed: ${UTF8ToString(condition)}, at: `+[filename?UTF8ToString(filename):"unknown filename",line,func?UTF8ToString(func):"unknown function"]);var __abort_js=()=>abort("");var AsciiToString=ptr=>{var str="";while(1){var ch=(growMemViews(),HEAPU8)[ptr++];if(!ch)return str;str+=String.fromCharCode(ch)}};var awaitingDependencies={};var registeredTypes={};var typeDependencies={};var BindingError=class BindingError extends Error{constructor(message){super(message);this.name="BindingError"}};var throwBindingError=message=>{throw new BindingError(message)};function sharedRegisterType(rawType,registeredInstance,options={}){var name=registeredInstance.name;if(!rawType){throwBindingError(`type "${name}" must have a positive integer typeid pointer`)}if(registeredTypes.hasOwnProperty(rawType)){if(options.ignoreDuplicateRegistrations){return}else{throwBindingError(`Cannot register type '${name}' twice`)}}registeredTypes[rawType]=registeredInstance;delete typeDependencies[rawType];if(awaitingDependencies.hasOwnProperty(rawType)){var callbacks=awaitingDependencies[rawType];delete awaitingDependencies[rawType];callbacks.forEach(cb=>cb())}}function registerType(rawType,registeredInstance,options={}){return sharedRegisterType(rawType,registeredInstance,options)}var integerReadValueFromPointer=(name,width,signed)=>{switch(width){case 1:return signed?pointer=>(growMemViews(),HEAP8)[pointer]:pointer=>(growMemViews(),HEAPU8)[pointer];case 2:return signed?pointer=>(growMemViews(),HEAP16)[pointer>>1]:pointer=>(growMemViews(),HEAPU16)[pointer>>1];case 4:return signed?pointer=>(growMemViews(),HEAP32)[pointer>>2]:pointer=>(growMemViews(),HEAPU32)[pointer>>2];case 8:return signed?pointer=>(growMemViews(),HEAP64)[pointer>>3]:pointer=>(growMemViews(),HEAPU64)[pointer>>3];default:throw new TypeError(`invalid integer width (${width}): ${name}`)}};var __embind_register_bigint=(primitiveType,name,size,minRange,maxRange)=>{name=AsciiToString(name);const isUnsignedType=minRange===0n;let fromWireType=value=>value;if(isUnsignedType){const bitSize=size*8;fromWireType=value=>BigInt.asUintN(bitSize,value);maxRange=fromWireType(maxRange)}registerType(primitiveType,{name,fromWireType,toWireType:(destructors,value)=>{if(typeof value=="number"){value=BigInt(value)}return value},readValueFromPointer:integerReadValueFromPointer(name,size,!isUnsignedType),destructorFunction:null})};var __embind_register_bool=(rawType,name,trueValue,falseValue)=>{name=AsciiToString(name);registerType(rawType,{name,fromWireType:function(wt){return!!wt},toWireType:function(destructors,o){return o?trueValue:falseValue},readValueFromPointer:function(pointer){return this.fromWireType((growMemViews(),HEAPU8)[pointer])},destructorFunction:null})};var emval_freelist=[];var emval_handles=[0,1,,1,null,1,true,1,false,1];var __emval_decref=handle=>{if(handle>9&&0===--emval_handles[handle+1]){emval_handles[handle]=undefined;emval_freelist.push(handle)}};var Emval={toValue:handle=>{if(!handle){throwBindingError(`Cannot use deleted val. handle = ${handle}`)}return emval_handles[handle]},toHandle:value=>{switch(value){case undefined:return 2;case null:return 4;case true:return 6;case false:return 8;default:{const handle=emval_freelist.pop()||emval_handles.length;emval_handles[handle]=value;emval_handles[handle+1]=1;return handle}}}};function readPointer(pointer){return this.fromWireType((growMemViews(),HEAPU32)[pointer>>2])}var EmValType={name:"emscripten::val",fromWireType:handle=>{var rv=Emval.toValue(handle);__emval_decref(handle);return rv},toWireType:(destructors,value)=>Emval.toHandle(value),readValueFromPointer:readPointer,destructorFunction:null};var __embind_register_emval=rawType=>registerType(rawType,EmValType);var floatReadValueFromPointer=(name,width)=>{switch(width){case 4:return function(pointer){return this.fromWireType((growMemViews(),HEAPF32)[pointer>>2])};case 8:return function(pointer){return this.fromWireType((growMemViews(),HEAPF64)[pointer>>3])};default:throw new TypeError(`invalid float width (${width}): ${name}`)}};var __embind_register_float=(rawType,name,size)=>{name=AsciiToString(name);registerType(rawType,{name,fromWireType:value=>value,toWireType:(destructors,value)=>value,readValueFromPointer:floatReadValueFromPointer(name,size),destructorFunction:null})};var __embind_register_integer=(primitiveType,name,size,minRange,maxRange)=>{name=AsciiToString(name);const isUnsignedType=minRange===0;let fromWireType=value=>value;if(isUnsignedType){var bitshift=32-8*size;fromWireType=value=>value<<bitshift>>>bitshift;maxRange=fromWireType(maxRange)}registerType(primitiveType,{name,fromWireType,toWireType:(destructors,value)=>value,readValueFromPointer:integerReadValueFromPointer(name,size,minRange!==0),destructorFunction:null})};var __embind_register_memory_view=(rawType,dataTypeIndex,name)=>{var typeMapping=[Int8Array,Uint8Array,Int16Array,Uint16Array,Int32Array,Uint32Array,Float32Array,Float64Array,BigInt64Array,BigUint64Array];var TA=typeMapping[dataTypeIndex];function decodeMemoryView(handle){var size=(growMemViews(),HEAPU32)[handle>>2];var data=(growMemViews(),HEAPU32)[handle+4>>2];return new TA((growMemViews(),HEAP8).buffer,data,size)}name=AsciiToString(name);registerType(rawType,{name,fromWireType:decodeMemoryView,readValueFromPointer:decodeMemoryView},{ignoreDuplicateRegistrations:true})};var stringToUTF8Array=(str,heap,outIdx,maxBytesToWrite)=>{if(!(maxBytesToWrite>0))return 0;var startIdx=outIdx;var endIdx=outIdx+maxBytesToWrite-1;for(var i=0;i<str.length;++i){var u=str.codePointAt(i);if(u<=127){if(outIdx>=endIdx)break;heap[outIdx++]=u}else if(u<=2047){if(outIdx+1>=endIdx)break;heap[outIdx++]=192|u>>6;heap[outIdx++]=128|u&63}else if(u<=65535){if(outIdx+2>=endIdx)break;heap[outIdx++]=224|u>>12;heap[outIdx++]=128|u>>6&63;heap[outIdx++]=128|u&63}else{if(outIdx+3>=endIdx)break;heap[outIdx++]=240|u>>18;heap[outIdx++]=128|u>>12&63;heap[outIdx++]=128|u>>6&63;heap[outIdx++]=128|u&63;i++}}heap[outIdx]=0;return outIdx-startIdx};var stringToUTF8=(str,outPtr,maxBytesToWrite)=>stringToUTF8Array(str,(growMemViews(),HEAPU8),outPtr,maxBytesToWrite);var lengthBytesUTF8=str=>{var len=0;for(var i=0;i<str.length;++i){var c=str.charCodeAt(i);if(c<=127){len++}else if(c<=2047){len+=2}else if(c>=55296&&c<=57343){len+=4;++i}else{len+=3}}return len};var __embind_register_std_string=(rawType,name)=>{name=AsciiToString(name);var stdStringIsUTF8=true;registerType(rawType,{name,fromWireType(value){var length=(growMemViews(),HEAPU32)[value>>2];var payload=value+4;var str;if(stdStringIsUTF8){str=UTF8ToString(payload,length,true)}else{str="";for(var i=0;i<length;++i){str+=String.fromCharCode((growMemViews(),HEAPU8)[payload+i])}}_free(value);return str},toWireType(destructors,value){if(value instanceof ArrayBuffer){value=new Uint8Array(value)}var length;var valueIsOfTypeString=typeof value=="string";if(!(valueIsOfTypeString||ArrayBuffer.isView(value)&&value.BYTES_PER_ELEMENT==1)){throwBindingError("Cannot pass non-string to std::string")}if(stdStringIsUTF8&&valueIsOfTypeString){length=lengthBytesUTF8(value)}else{length=value.length}var base=_malloc(4+length+1);var ptr=base+4;(growMemViews(),HEAPU32)[base>>2]=length;if(valueIsOfTypeString){if(stdStringIsUTF8){stringToUTF8(value,ptr,length+1)}else{for(var i=0;i<length;++i){var charCode=value.charCodeAt(i);if(charCode>255){_free(base);throwBindingError("String has UTF-16 code units that do not fit in 8 bits")}(growMemViews(),HEAPU8)[ptr+i]=charCode}}}else{(growMemViews(),HEAPU8).set(value,ptr)}if(destructors!==null){destructors.push(_free,base)}return base},readValueFromPointer:readPointer,destructorFunction(ptr){_free(ptr)}})};var UTF16Decoder=globalThis.TextDecoder?new TextDecoder("utf-16le"):undefined;var UTF16ToString=(ptr,maxBytesToRead,ignoreNul)=>{var idx=ptr>>1;var endIdx=findStringEnd((growMemViews(),HEAPU16),idx,maxBytesToRead/2,ignoreNul);if(endIdx-idx>16&&UTF16Decoder)return UTF16Decoder.decode((growMemViews(),HEAPU16).slice(idx,endIdx));var str="";for(var i=idx;i<endIdx;++i){var codeUnit=(growMemViews(),HEAPU16)[i];str+=String.fromCharCode(codeUnit)}return str};var stringToUTF16=(str,outPtr,maxBytesToWrite)=>{maxBytesToWrite??=2147483647;if(maxBytesToWrite<2)return 0;maxBytesToWrite-=2;var startPtr=outPtr;var numCharsToWrite=maxBytesToWrite<str.length*2?maxBytesToWrite/2:str.length;for(var i=0;i<numCharsToWrite;++i){var codeUnit=str.charCodeAt(i);(growMemViews(),HEAP16)[outPtr>>1]=codeUnit;outPtr+=2}(growMemViews(),HEAP16)[outPtr>>1]=0;return outPtr-startPtr};var lengthBytesUTF16=str=>str.length*2;var UTF32ToString=(ptr,maxBytesToRead,ignoreNul)=>{var str="";var startIdx=ptr>>2;for(var i=0;!(i>=maxBytesToRead/4);i++){var utf32=(growMemViews(),HEAPU32)[startIdx+i];if(!utf32&&!ignoreNul)break;str+=String.fromCodePoint(utf32)}return str};var stringToUTF32=(str,outPtr,maxBytesToWrite)=>{maxBytesToWrite??=2147483647;if(maxBytesToWrite<4)return 0;var startPtr=outPtr;var endPtr=startPtr+maxBytesToWrite-4;for(var i=0;i<str.length;++i){var codePoint=str.codePointAt(i);if(codePoint>65535){i++}(growMemViews(),HEAP32)[outPtr>>2]=codePoint;outPtr+=4;if(outPtr+4>endPtr)break}(growMemViews(),HEAP32)[outPtr>>2]=0;return outPtr-startPtr};var lengthBytesUTF32=str=>{var len=0;for(var i=0;i<str.length;++i){var codePoint=str.codePointAt(i);if(codePoint>65535){i++}len+=4}return len};var __embind_register_std_wstring=(rawType,charSize,name)=>{name=AsciiToString(name);var decodeString,encodeString,lengthBytesUTF;if(charSize===2){decodeString=UTF16ToString;encodeString=stringToUTF16;lengthBytesUTF=lengthBytesUTF16}else{decodeString=UTF32ToString;encodeString=stringToUTF32;lengthBytesUTF=lengthBytesUTF32}registerType(rawType,{name,fromWireType:value=>{var length=(growMemViews(),HEAPU32)[value>>2];var str=decodeString(value+4,length*charSize,true);_free(value);return str},toWireType:(destructors,value)=>{if(!(typeof value=="string")){throwBindingError(`Cannot pass non-string to C++ string type ${name}`)}var length=lengthBytesUTF(value);var ptr=_malloc(4+length+charSize);(growMemViews(),HEAPU32)[ptr>>2]=length/charSize;encodeString(value,ptr+4,length+charSize);if(destructors!==null){destructors.push(_free,ptr)}return ptr},readValueFromPointer:readPointer,destructorFunction(ptr){_free(ptr)}})};var __embind_register_void=(rawType,name)=>{name=AsciiToString(name);registerType(rawType,{isVoid:true,name,fromWireType:()=>undefined,toWireType:(destructors,o)=>undefined})};var _emscripten_get_now;if(globalThis.performance&&performance.now){_emscripten_get_now=()=>performance.now()}else{_emscripten_get_now=Date.now}var nowIsMonotonic=!!globalThis.performance?.now;var INT53_MAX=9007199254740992;var INT53_MIN=-9007199254740992;var bigintToI53Checked=num=>num<INT53_MIN||num>INT53_MAX?NaN:Number(num);var readEmAsmArgsArray=[];var readEmAsmArgs=(sigPtr,buf)=>{readEmAsmArgsArray.length=0;var ch;while(ch=(growMemViews(),HEAPU8)[sigPtr++]){var wide=ch!=105;wide&=ch!=112;buf+=wide&&buf%8?4:0;readEmAsmArgsArray.push(ch==112?(growMemViews(),HEAPU32)[buf>>2]:ch==106?(growMemViews(),HEAP64)[buf>>3]:ch==105?(growMemViews(),HEAP32)[buf>>2]:(growMemViews(),HEAPF64)[buf>>3]);buf+=wide?8:4}return readEmAsmArgsArray};var runEmAsmFunction=(code,sigPtr,argbuf)=>{var args=readEmAsmArgs(sigPtr,argbuf);return ASM_CONSTS[code](...args)};var _emscripten_asm_const_double=(code,sigPtr,argbuf)=>runEmAsmFunction(code,sigPtr,argbuf);var _emscripten_asm_const_int=(code,sigPtr,argbuf)=>runEmAsmFunction(code,sigPtr,argbuf);var _emscripten_set_main_loop_timing=(mode,value)=>{MainLoop.timingMode=mode;MainLoop.timingValue=value;if(!MainLoop.func){return 1}if(!MainLoop.running){MainLoop.running=true}if(mode==0){MainLoop.scheduler=function MainLoop_scheduler_setTimeout(){var timeUntilNextTick=Math.max(0,MainLoop.tickStartTime+value-_emscripten_get_now())|0;setTimeout(MainLoop.runner,timeUntilNextTick)};MainLoop.method="timeout"}else if(mode==1){MainLoop.scheduler=function MainLoop_scheduler_rAF(){MainLoop.requestAnimationFrame(MainLoop.runner)};MainLoop.method="rAF"}else if(mode==2){if(!MainLoop.setImmediate){if(globalThis.setImmediate){MainLoop.setImmediate=setImmediate}else{var setImmediates=[];var emscriptenMainLoopMessageId="setimmediate";var MainLoop_setImmediate_messageHandler=event=>{if(event.data===emscriptenMainLoopMessageId||event.data.target===emscriptenMainLoopMessageId){event.stopPropagation();setImmediates.shift()()}};addEventListener("message",MainLoop_setImmediate_messageHandler,true);MainLoop.setImmediate=func=>{setImmediates.push(func);if(ENVIRONMENT_IS_WORKER){Module["setImmediates"]??=[];Module["setImmediates"].push(func);postMessage({target:emscriptenMainLoopMessageId})}else postMessage(emscriptenMainLoopMessageId,"*")}}}MainLoop.scheduler=function MainLoop_scheduler_setImmediate(){MainLoop.setImmediate(MainLoop.runner)};MainLoop.method="immediate"}return 0};var setMainLoop=(iterFunc,fps,simulateInfiniteLoop,arg,noSetTiming)=>{MainLoop.func=iterFunc;MainLoop.arg=arg;var thisMainLoopId=MainLoop.currentlyRunningMainloop;function checkIsRunning(){if(thisMainLoopId<MainLoop.currentlyRunningMainloop){maybeExit();return false}return true}MainLoop.running=false;MainLoop.runner=function MainLoop_runner(){if(ABORT)return;if(MainLoop.queue.length>0){var start=Date.now();var blocker=MainLoop.queue.shift();blocker.func(blocker.arg);if(MainLoop.remainingBlockers){var remaining=MainLoop.remainingBlockers;var next=remaining%1==0?remaining-1:Math.floor(remaining);if(blocker.counted){MainLoop.remainingBlockers=next}else{next=next+.5;MainLoop.remainingBlockers=(8*remaining+next)/9}}MainLoop.updateStatus();if(!checkIsRunning())return;setTimeout(MainLoop.runner,0);return}if(!checkIsRunning())return;MainLoop.currentFrameNumber=MainLoop.currentFrameNumber+1|0;if(MainLoop.timingMode==1&&MainLoop.timingValue>1&&MainLoop.currentFrameNumber%MainLoop.timingValue!=0){MainLoop.scheduler();return}else if(MainLoop.timingMode==0){MainLoop.tickStartTime=_emscripten_get_now()}MainLoop.runIter(iterFunc);if(!checkIsRunning())return;MainLoop.scheduler()};if(!noSetTiming){if(fps>0){_emscripten_set_main_loop_timing(0,1e3/fps)}else{_emscripten_set_main_loop_timing(1,1)}MainLoop.scheduler()}if(simulateInfiniteLoop){throw"unwind"}};var MainLoop={running:false,scheduler:null,method:"",currentlyRunningMainloop:0,func:null,arg:0,timingMode:0,timingValue:0,currentFrameNumber:0,queue:[],preMainLoop:[],postMainLoop:[],pause(){MainLoop.scheduler=null;MainLoop.currentlyRunningMainloop++},resume(){MainLoop.currentlyRunningMainloop++;var timingMode=MainLoop.timingMode;var timingValue=MainLoop.timingValue;var func=MainLoop.func;MainLoop.func=null;setMainLoop(func,0,false,MainLoop.arg,true);_emscripten_set_main_loop_timing(timingMode,timingValue);MainLoop.scheduler()},updateStatus(){if(Module["setStatus"]){var message=Module["statusMessage"]||"Please wait...";var remaining=MainLoop.remainingBlockers??0;var expected=MainLoop.expectedBlockers??0;if(remaining){if(remaining<expected){Module["setStatus"](`{message} ({expected - remaining}/{expected})`)}else{Module["setStatus"](message)}}else{Module["setStatus"]("")}}},init(){Module["preMainLoop"]&&MainLoop.preMainLoop.push(Module["preMainLoop"]);Module["postMainLoop"]&&MainLoop.postMainLoop.push(Module["postMainLoop"])},runIter(func){if(ABORT)return;for(var pre of MainLoop.preMainLoop){if(pre()===false){return}}callUserCallback(func);for(var post of MainLoop.postMainLoop){post()}},nextRAF:0,fakeRequestAnimationFrame(func){var now=Date.now();if(MainLoop.nextRAF===0){MainLoop.nextRAF=now+1e3/60}else{while(now+2>=MainLoop.nextRAF){MainLoop.nextRAF+=1e3/60}}var delay=Math.max(MainLoop.nextRAF-now,0);setTimeout(func,delay)},requestAnimationFrame(func){if(globalThis.requestAnimationFrame){requestAnimationFrame(func)}else{MainLoop.fakeRequestAnimationFrame(func)}}};var _emscripten_cancel_main_loop=()=>{MainLoop.pause();MainLoop.func=null};var emAudio={};var emAudioCounter=0;var emscriptenRegisterAudioObject=object=>{emAudio[++emAudioCounter]=object;return emAudioCounter};var emscriptenGetAudioObject=objectHandle=>emAudio[objectHandle];var _emscripten_create_audio_context=options=>{var ctx=window.AudioContext||window.webkitAudioContext;function readRenderSizeHint(val){return val<0?"hardware":val||"default"}var opts=options?{latencyHint:UTF8ToString((growMemViews(),HEAPU32)[options>>2])||undefined,sampleRate:(growMemViews(),HEAPU32)[options+4>>2]||undefined,renderSizeHint:readRenderSizeHint((growMemViews(),HEAP32)[options+8>>2])}:undefined;return ctx&&emscriptenRegisterAudioObject(new ctx(opts))};var emscriptenGetContextQuantumSize=contextHandle=>emAudio[contextHandle]["renderQuantumSize"]||128;var _emscripten_create_wasm_audio_worklet_node=(contextHandle,name,options,callback,userData)=>{function readChannelCountArray(heapIndex,numOutputs){if(!heapIndex)return undefined;heapIndex=heapIndex>>2;var channelCounts=[];while(numOutputs--)channelCounts.push((growMemViews(),HEAPU32)[heapIndex++]);return channelCounts}var optionsOutputs=options?(growMemViews(),HEAP32)[options+4>>2]:0;var opts=options?{numberOfInputs:(growMemViews(),HEAP32)[options>>2],numberOfOutputs:optionsOutputs,outputChannelCount:readChannelCountArray((growMemViews(),HEAPU32)[options+8>>2],optionsOutputs),channelCount:(growMemViews(),HEAPU32)[options+12>>2]||undefined,channelCountMode:[,"clamped-max","explicit"][(growMemViews(),HEAP32)[options+16>>2]],channelInterpretation:[,"discrete"][(growMemViews(),HEAP32)[options+20>>2]],processorOptions:{callback,userData,samplesPerChannel:emscriptenGetContextQuantumSize(contextHandle)}}:undefined;return emscriptenRegisterAudioObject(new AudioWorkletNode(emAudio[contextHandle],UTF8ToString(name),opts))};var _emscripten_create_wasm_audio_worklet_processor_async=(contextHandle,options,callback,userData)=>{var processorName=UTF8ToString((growMemViews(),HEAPU32)[options>>2]);var numAudioParams=(growMemViews(),HEAP32)[options+4>>2];var audioParamDescriptors=(growMemViews(),HEAPU32)[options+8>>2];var audioParams=[];var paramIndex=0;while(numAudioParams--){audioParams.push({name:paramIndex++,defaultValue:(growMemViews(),HEAPF32)[audioParamDescriptors>>2],minValue:(growMemViews(),HEAPF32)[audioParamDescriptors+4>>2],maxValue:(growMemViews(),HEAPF32)[audioParamDescriptors+8>>2],automationRate:((growMemViews(),HEAP32)[audioParamDescriptors+12>>2]?"k":"a")+"-rate"});audioParamDescriptors+=16}emAudio[contextHandle].audioWorklet["port"].postMessage({_wpn:processorName,audioParams,contextHandle,callback,userData})};var _emscripten_destroy_audio_context=contextHandle=>{emAudio[contextHandle].suspend();delete emAudio[contextHandle]};var _emscripten_destroy_web_audio_node=objectHandle=>{emAudio[objectHandle].disconnect();delete emAudio[objectHandle]};var getHeapMax=()=>2147483648;var alignMemory=(size,alignment)=>Math.ceil(size/alignment)*alignment;var growMemory=size=>{var oldHeapSize=wasmMemory.buffer.byteLength;var pages=(size-oldHeapSize+65535)/65536|0;try{wasmMemory.grow(pages);updateMemoryViews();return 1}catch(e){}};var _emscripten_resize_heap=requestedSize=>{var oldSize=(growMemViews(),HEAPU8).length;requestedSize>>>=0;if(requestedSize<=oldSize){return false}var maxHeapSize=getHeapMax();if(requestedSize>maxHeapSize){return false}for(var cutDown=1;cutDown<=4;cutDown*=2){var overGrownHeapSize=oldSize*(1+.2/cutDown);overGrownHeapSize=Math.min(overGrownHeapSize,requestedSize+100663296);var newSize=Math.min(maxHeapSize,alignMemory(Math.max(requestedSize,overGrownHeapSize),65536));var replacement=growMemory(newSize);if(replacement){return true}}return false};var _emscripten_set_main_loop=(func,fps,simulateInfiniteLoop)=>{var iterFunc=()=>dynCall_v(func);setMainLoop(iterFunc,fps,simulateInfiniteLoop)};var safeSetTimeout=(func,timeout)=>setTimeout(()=>{callUserCallback(func)},timeout);var _emscripten_sleep=ms=>Asyncify.handleSleep(wakeUp=>safeSetTimeout(wakeUp,ms));_emscripten_sleep.isAsync=true;var _wasmWorkersID=1;var _emAudioDispatchProcessorCallback=e=>{var data=e.data;var wasmCall=data["_wsc"];wasmCall&&getWasmTableEntry(wasmCall)(...data.args)};var stackAlloc=sz=>__emscripten_stack_alloc(sz);var _emscripten_start_wasm_audio_worklet_thread_async=(contextHandle,stackLowestAddress,stackSize,callback,userData)=>{var audioContext=emAudio[contextHandle];var audioWorklet=audioContext.audioWorklet;var audioWorkletCreationFailed=()=>{((a1,a2,a3)=>dynCall_viii(callback,a1,a2,a3))(contextHandle,0,userData)};if(!audioWorklet){return audioWorkletCreationFailed()}audioWorklet.addModule(locateFile("amy.js")).then(()=>{if(!audioWorklet["port"]){audioWorklet["port"]={postMessage:msg=>{if(msg["_boot"]){audioWorklet.bootstrapMessage=new AudioWorkletNode(audioContext,"em-bootstrap",{processorOptions:msg});audioWorklet.bootstrapMessage["port"].onmessage=msg=>{audioWorklet["port"].onmessage(msg)}}else{audioWorklet.bootstrapMessage["port"].postMessage(msg)}}}}audioWorklet["port"].postMessage({_boot:1,wwID:_wasmWorkersID++,wasm:wasmModule,wasmMemory,stackLowestAddress,stackSize});audioWorklet["port"].onmessage=_emAudioDispatchProcessorCallback;((a1,a2,a3)=>dynCall_viii(callback,a1,a2,a3))(contextHandle,1,userData)}).catch(audioWorkletCreationFailed)};var _fd_close=fd=>52;function _fd_seek(fd,offset,whence,newOffset){offset=bigintToI53Checked(offset);return 70}var printCharBuffers=[null,[],[]];var printChar=(stream,curr)=>{var buffer=printCharBuffers[stream];if(curr===0||curr===10){(stream===1?out:err)(UTF8ArrayToString(buffer));buffer.length=0}else{buffer.push(curr)}};var _fd_write=(fd,iov,iovcnt,pnum)=>{var num=0;for(var i=0;i<iovcnt;i++){var ptr=(growMemViews(),HEAPU32)[iov>>2];var len=(growMemViews(),HEAPU32)[iov+4>>2];iov+=8;for(var j=0;j<len;j++){printChar(fd,(growMemViews(),HEAPU8)[ptr+j])}num+=len}(growMemViews(),HEAPU32)[pnum>>2]=num;return 0};var runAndAbortIfError=func=>{try{return func()}catch(e){abort(e)}};var runtimeKeepalivePush=()=>{runtimeKeepaliveCounter+=1};var runtimeKeepalivePop=()=>{runtimeKeepaliveCounter-=1};var Asyncify={instrumentWasmImports(imports){var importPattern=/^(invoke_.*|__asyncjs__.*)$/;for(let[x,original]of Object.entries(imports)){if(typeof original=="function"){let isAsyncifyImport=original.isAsync||importPattern.test(x)}}},instrumentFunction(original){var wrapper=(...args)=>{Asyncify.exportCallStack.push(original);try{return original(...args)}finally{if(!ABORT){var top=Asyncify.exportCallStack.pop();Asyncify.maybeStopUnwind()}}};Asyncify.funcWrappers.set(original,wrapper);return wrapper},instrumentWasmExports(exports){var ret={};for(let[x,original]of Object.entries(exports)){if(typeof original=="function"){var wrapper=Asyncify.instrumentFunction(original);ret[x]=wrapper}else{ret[x]=original}}return ret},State:{Normal:0,Unwinding:1,Rewinding:2,Disabled:3},state:0,StackSize:128e3,currData:null,handleSleepReturnValue:0,exportCallStack:[],callstackFuncToId:new Map,callStackIdToFunc:new Map,funcWrappers:new Map,callStackId:0,asyncPromiseHandlers:null,sleepCallbacks:[],getCallStackId(func){if(!Asyncify.callstackFuncToId.has(func)){var id=Asyncify.callStackId++;Asyncify.callstackFuncToId.set(func,id);Asyncify.callStackIdToFunc.set(id,func)}return Asyncify.callstackFuncToId.get(func)},maybeStopUnwind(){if(Asyncify.currData&&Asyncify.state===Asyncify.State.Unwinding&&Asyncify.exportCallStack.length===0){Asyncify.state=Asyncify.State.Normal;runAndAbortIfError(_asyncify_stop_unwind);if(typeof Fibers!="undefined"){Fibers.trampoline()}}},whenDone(){return new Promise((resolve,reject)=>{Asyncify.asyncPromiseHandlers={resolve,reject}})},allocateData(){var ptr=_malloc(12+Asyncify.StackSize);Asyncify.setDataHeader(ptr,ptr+12,Asyncify.StackSize);Asyncify.setDataRewindFunc(ptr);return ptr},setDataHeader(ptr,stack,stackSize){(growMemViews(),HEAPU32)[ptr>>2]=stack;(growMemViews(),HEAPU32)[ptr+4>>2]=stack+stackSize},setDataRewindFunc(ptr){var bottomOfCallStack=Asyncify.exportCallStack[0];var rewindId=Asyncify.getCallStackId(bottomOfCallStack);(growMemViews(),HEAP32)[ptr+8>>2]=rewindId},getDataRewindFunc(ptr){var id=(growMemViews(),HEAP32)[ptr+8>>2];var func=Asyncify.callStackIdToFunc.get(id);return func},doRewind(ptr){var original=Asyncify.getDataRewindFunc(ptr);var func=Asyncify.funcWrappers.get(original);return func()},handleSleep(startAsync){if(ABORT)return;if(Asyncify.state===Asyncify.State.Normal){var reachedCallback=false;var reachedAfterCallback=false;startAsync((handleSleepReturnValue=0)=>{if(ABORT)return;Asyncify.handleSleepReturnValue=handleSleepReturnValue;reachedCallback=true;if(!reachedAfterCallback){return}Asyncify.state=Asyncify.State.Rewinding;runAndAbortIfError(()=>_asyncify_start_rewind(Asyncify.currData));if(typeof MainLoop!="undefined"&&MainLoop.func){MainLoop.resume()}var asyncWasmReturnValue,isError=false;try{asyncWasmReturnValue=Asyncify.doRewind(Asyncify.currData)}catch(err){asyncWasmReturnValue=err;isError=true}var handled=false;if(!Asyncify.currData){var asyncPromiseHandlers=Asyncify.asyncPromiseHandlers;if(asyncPromiseHandlers){Asyncify.asyncPromiseHandlers=null;(isError?asyncPromiseHandlers.reject:asyncPromiseHandlers.resolve)(asyncWasmReturnValue);handled=true}}if(isError&&!handled){throw asyncWasmReturnValue}});reachedAfterCallback=true;if(!reachedCallback){Asyncify.state=Asyncify.State.Unwinding;Asyncify.currData=Asyncify.allocateData();if(typeof MainLoop!="undefined"&&MainLoop.func){MainLoop.pause()}runAndAbortIfError(()=>_asyncify_start_unwind(Asyncify.currData))}}else if(Asyncify.state===Asyncify.State.Rewinding){Asyncify.state=Asyncify.State.Normal;runAndAbortIfError(_asyncify_stop_rewind);_free(Asyncify.currData);Asyncify.currData=null;Asyncify.sleepCallbacks.forEach(callUserCallback)}else{abort(`invalid state: ${Asyncify.state}`)}return Asyncify.handleSleepReturnValue},handleAsync:startAsync=>Asyncify.handleSleep(wakeUp=>{startAsync().then(wakeUp)})};var getCFunc=ident=>{var func=Module["_"+ident];return func};var writeArrayToMemory=(array,buffer)=>{(growMemViews(),HEAP8).set(array,buffer)};var stringToUTF8OnStack=str=>{var size=lengthBytesUTF8(str)+1;var ret=stackAlloc(size);stringToUTF8(str,ret,size);return ret};var ccall=(ident,returnType,argTypes,args,opts)=>{var toC={string:str=>{var ret=0;if(str!==null&&str!==undefined&&str!==0){ret=stringToUTF8OnStack(str)}return ret},array:arr=>{var ret=stackAlloc(arr.length);writeArrayToMemory(arr,ret);return ret}};function convertReturnValue(ret){if(returnType==="string"){return UTF8ToString(ret)}if(returnType==="boolean")return Boolean(ret);return ret}var func=getCFunc(ident);var cArgs=[];var stack=0;if(args){for(var i=0;i<args.length;i++){var converter=toC[argTypes[i]];if(converter){if(stack===0)stack=stackSave();cArgs[i]=converter(args[i])}else{cArgs[i]=args[i]}}}var previousAsync=Asyncify.currData;var ret=func(...cArgs);function onDone(ret){runtimeKeepalivePop();if(stack!==0)stackRestore(stack);return convertReturnValue(ret)}var asyncMode=opts?.async;runtimeKeepalivePush();if(Asyncify.currData!=previousAsync){return Asyncify.whenDone().then(onDone)}ret=onDone(ret);if(asyncMode)return Promise.resolve(ret);return ret};var cwrap=(ident,returnType,argTypes,opts)=>{var numericArgs=!argTypes||argTypes.every(type=>type==="number"||type==="boolean");var numericRet=returnType!=="string";if(numericRet&&numericArgs&&!opts){return getCFunc(ident)}return(...args)=>ccall(ident,returnType,argTypes,args,opts)};Module["requestAnimationFrame"]=MainLoop.requestAnimationFrame;Module["pauseMainLoop"]=MainLoop.pause;Module["resumeMainLoop"]=MainLoop.resume;MainLoop.init();{initMemory();if(Module["noExitRuntime"])noExitRuntime=Module["noExitRuntime"];if(Module["print"])out=Module["print"];if(Module["printErr"])err=Module["printErr"];if(Module["wasmBinary"])wasmBinary=Module["wasmBinary"];if(Module["arguments"])arguments_=Module["arguments"];if(Module["thisProgram"])thisProgram=Module["thisProgram"];if(Module["preInit"]){if(typeof Module["preInit"]=="function")Module["preInit"]=[Module["preInit"]];while(Module["preInit"].length>0){Module["preInit"].shift()()}}}Module["wasmMemory"]=wasmMemory;Module["ccall"]=ccall;Module["cwrap"]=cwrap;var ASM_CONSTS={4514412:()=>typeof amy_render_js_hook==="function"?1:0,4514473:($0,$1,$2,$3,$4)=>{if(!Module.wasmMemory)Module.wasmMemory=wasmMemory;return amy_render_js_hook($0,$1,$2,$3,$4,Module)},4514588:()=>{if(typeof amy_block_processed_js_hook==="function"){amy_block_processed_js_hook()}},4514681:($0,$1,$2,$3)=>{if(typeof amy_bus_postprocess_js_hook==="function"){if(!Module.wasmMemory)Module.wasmMemory=wasmMemory;amy_bus_postprocess_js_hook($0,$1,$2,$3,Module)}},4514853:($0,$1)=>{if(typeof amy_shared_open==="function"){return amy_shared_open(UTF8ToString($0),UTF8ToString($1))}return 0},4514974:$0=>{if(typeof amy_shared_close==="function"){amy_shared_close($0)}},4515048:($0,$1,$2,$3)=>{if(typeof amy_shared_read==="function"){return amy_shared_read($0,$1,$2,$3)}return 0},4515149:($0,$1,$2)=>{if(typeof amy_shared_write==="function"){return amy_shared_write($0,$1,$2)}return 0},4515248:$0=>{if(typeof amy_shared_close==="function"){amy_shared_close($0)}},4515322:$0=>{if(typeof amy_sequencer_js_hook==="function"){amy_sequencer_js_hook($0)}},4515405:()=>{if(typeof cv_1_voltage!="undefined"){return cv_1_voltage}else{return 0}},4515492:()=>{if(typeof cv_2_voltage!="undefined"){return cv_2_voltage}else{return 0}},4515579:($0,$1,$2,$3,$4)=>{if(typeof window==="undefined"||(window.AudioContext||window.webkitAudioContext)===undefined){return 0}if(typeof window.miniaudio==="undefined"){window.miniaudio={referenceCount:0};window.miniaudio.device_type={};window.miniaudio.device_type.playback=$0;window.miniaudio.device_type.capture=$1;window.miniaudio.device_type.duplex=$2;window.miniaudio.device_state={};window.miniaudio.device_state.stopped=$3;window.miniaudio.device_state.started=$4;miniaudio.devices=[];miniaudio.track_device=function(device){for(var iDevice=0;iDevice<miniaudio.devices.length;++iDevice){if(miniaudio.devices[iDevice]==null){miniaudio.devices[iDevice]=device;return iDevice}}miniaudio.devices.push(device);return miniaudio.devices.length-1};miniaudio.untrack_device_by_index=function(deviceIndex){miniaudio.devices[deviceIndex]=null;while(miniaudio.devices.length>0){if(miniaudio.devices[miniaudio.devices.length-1]==null){miniaudio.devices.pop()}else{break}}};miniaudio.untrack_device=function(device){for(var iDevice=0;iDevice<miniaudio.devices.length;++iDevice){if(miniaudio.devices[iDevice]==device){return miniaudio.untrack_device_by_index(iDevice)}}};miniaudio.get_device_by_index=function(deviceIndex){return miniaudio.devices[deviceIndex]};miniaudio.unlock_event_types=function(){return["touchend","click"]}();miniaudio.unlock=function(){for(var i=0;i<miniaudio.devices.length;++i){var device=miniaudio.devices[i];if(device!=null&&device.webaudio!=null&&device.state===window.miniaudio.device_state.started){device.webaudio.resume().then(()=>{Module._ma_device__on_notification_unlocked(device.pDevice)},error=>{console.error("Failed to resume audiocontext",error)})}}miniaudio.unlock_event_types.map(function(event_type){document.removeEventListener(event_type,miniaudio.unlock,true)})};miniaudio.unlock_event_types.map(function(event_type){document.addEventListener(event_type,miniaudio.unlock,true)})}window.miniaudio.referenceCount+=1;return 1},4517737:()=>{if(typeof window.miniaudio!=="undefined"){window.miniaudio.referenceCount-=1;if(window.miniaudio.referenceCount===0){delete window.miniaudio}}},4517901:()=>navigator.mediaDevices!==undefined&&navigator.mediaDevices.getUserMedia!==undefined,4518005:()=>{try{var temp=new(window.AudioContext||window.webkitAudioContext);var sampleRate=temp.sampleRate;temp.close();return sampleRate}catch(e){return 0}},4518176:$0=>miniaudio.track_device({webaudio:emscriptenGetAudioObject($0),state:1}),4518265:($0,$1)=>{var getUserMediaResult=0;var audioWorklet=emscriptenGetAudioObject($0);var audioContext=emscriptenGetAudioObject($1);navigator.mediaDevices.getUserMedia({audio:true,video:false}).then(function(stream){audioContext.streamNode=audioContext.createMediaStreamSource(stream);audioContext.streamNode.connect(audioWorklet);audioWorklet.connect(audioContext.destination);getUserMediaResult=0}).catch(function(error){console.log("navigator.mediaDevices.getUserMedia Failed: "+error);getUserMediaResult=-1});return getUserMediaResult},4518827:($0,$1)=>{var audioWorklet=emscriptenGetAudioObject($0);var audioContext=emscriptenGetAudioObject($1);audioWorklet.connect(audioContext.destination);return 0},4518987:$0=>emscriptenGetAudioObject($0).sampleRate,4519039:$0=>{var device=miniaudio.get_device_by_index($0);if(device.streamNode!==undefined){device.streamNode.disconnect();device.streamNode=undefined}},4519195:$0=>{miniaudio.untrack_device_by_index($0)},4519238:$0=>{var device=miniaudio.get_device_by_index($0);device.webaudio.resume();device.state=miniaudio.device_state.started},4519363:$0=>{var device=miniaudio.get_device_by_index($0);device.webaudio.suspend();device.state=miniaudio.device_state.stopped},4519489:($0,$1,$2)=>{if(typeof amy_external_midi_input_js_hook==="function"){amy_external_midi_input_js_hook((growMemViews(),HEAPU8).subarray($0,$0+$1),$1,$2)}},4519620:($0,$1)=>{if(midiOutputDevice!=null){midiOutputDevice.send((growMemViews(),HEAPU8).subarray($0,$0+$1))}}};var _free,_malloc,_amy_set_render_load_threshold,_amy_sysclock,_amy_add_event,_cos_lut,_amy_pcm_alloc,_amy_pcm_write,_yield_synth_commands,_size_of_amy_event,_amy_dump_state_to_string,_sequencer_ticks,_ma_device__on_notification_unlocked,_ma_malloc_emscripten,_ma_free_emscripten,_ma_device_process_pcm_frames_capture__webaudio,_ma_device_process_pcm_frames_playback__webaudio,_amy_live_start_web_audioin,_amy_live_start_web,_amy_live_stop,_amy_add_message,_amy_process_single_midi_byte,_amy_get_output_buffer,_amy_get_input_buffer,_amy_set_external_input_buffer,_amy_set_external_hook_context,_amy_get_external_hook_context,_amy_send_wire_from_sysex,_amy_start_web,_amy_bleep,_amy_start_web_no_synths,_amy_get_render_load,_set_cv_from_osc,__embind_initialize_bindings,__emscripten_stack_restore,__emscripten_stack_alloc,_emscripten_stack_get_current,__emscripten_wasm_worker_initialize,dynCall_iiii,dynCall_iii,dynCall_vi,dynCall_vii,dynCall_ii,dynCall_iiiii,dynCall_viii,dynCall_viiii,dynCall_v,dynCall_iiiiiiii,dynCall_iiiji,dynCall_iiiiiii,dynCall_jii,dynCall_fi,dynCall_jiji,dynCall_iidiiii,dynCall_viiiiii,dynCall_viiiii,_asyncify_start_unwind,_asyncify_stop_unwind,_asyncify_start_rewind,_asyncify_stop_rewind,__indirect_function_table,wasmTable;function assignWasmExports(wasmExports){_free=Module["_free"]=wasmExports["E"];_malloc=Module["_malloc"]=wasmExports["F"];_amy_set_render_load_threshold=Module["_amy_set_render_load_threshold"]=wasmExports["H"];_amy_sysclock=Module["_amy_sysclock"]=wasmExports["I"];_amy_add_event=Module["_amy_add_event"]=wasmExports["J"];_cos_lut=Module["_cos_lut"]=wasmExports["K"];_amy_pcm_alloc=Module["_amy_pcm_alloc"]=wasmExports["L"];_amy_pcm_write=Module["_amy_pcm_write"]=wasmExports["M"];_yield_synth_commands=Module["_yield_synth_commands"]=wasmExports["N"];_size_of_amy_event=Module["_size_of_amy_event"]=wasmExports["O"];_amy_dump_state_to_string=Module["_amy_dump_state_to_string"]=wasmExports["P"];_sequencer_ticks=Module["_sequencer_ticks"]=wasmExports["Q"];_ma_device__on_notification_unlocked=Module["_ma_device__on_notification_unlocked"]=wasmExports["R"];_ma_malloc_emscripten=Module["_ma_malloc_emscripten"]=wasmExports["S"];_ma_free_emscripten=Module["_ma_free_emscripten"]=wasmExports["T"];_ma_device_process_pcm_frames_capture__webaudio=Module["_ma_device_process_pcm_frames_capture__webaudio"]=wasmExports["U"];_ma_device_process_pcm_frames_playback__webaudio=Module["_ma_device_process_pcm_frames_playback__webaudio"]=wasmExports["V"];_amy_live_start_web_audioin=Module["_amy_live_start_web_audioin"]=wasmExports["W"];_amy_live_start_web=Module["_amy_live_start_web"]=wasmExports["X"];_amy_live_stop=Module["_amy_live_stop"]=wasmExports["Y"];_amy_add_message=Module["_amy_add_message"]=wasmExports["Z"];_amy_process_single_midi_byte=Module["_amy_process_single_midi_byte"]=wasmExports["_"];_amy_get_output_buffer=Module["_amy_get_output_buffer"]=wasmExports["$"];_amy_get_input_buffer=Module["_amy_get_input_buffer"]=wasmExports["aa"];_amy_set_external_input_buffer=Module["_amy_set_external_input_buffer"]=wasmExports["ba"];_amy_set_external_hook_context=Module["_amy_set_external_hook_context"]=wasmExports["ca"];_amy_get_external_hook_context=Module["_amy_get_external_hook_context"]=wasmExports["da"];_amy_send_wire_from_sysex=Module["_amy_send_wire_from_sysex"]=wasmExports["ea"];_amy_start_web=Module["_amy_start_web"]=wasmExports["fa"];_amy_bleep=Module["_amy_bleep"]=wasmExports["ga"];_amy_start_web_no_synths=Module["_amy_start_web_no_synths"]=wasmExports["ha"];_amy_get_render_load=Module["_amy_get_render_load"]=wasmExports["ia"];_set_cv_from_osc=Module["_set_cv_from_osc"]=wasmExports["ja"];__embind_initialize_bindings=wasmExports["ka"];__emscripten_stack_restore=wasmExports["la"];__emscripten_stack_alloc=wasmExports["ma"];_emscripten_stack_get_current=wasmExports["na"];__emscripten_wasm_worker_initialize=wasmExports["oa"];dynCall_iiii=dynCalls["iiii"]=wasmExports["pa"];dynCall_iii=dynCalls["iii"]=wasmExports["qa"];dynCall_vi=dynCalls["vi"]=wasmExports["ra"];dynCall_vii=dynCalls["vii"]=wasmExports["sa"];dynCall_ii=dynCalls["ii"]=wasmExports["ta"];dynCall_iiiii=dynCalls["iiiii"]=wasmExports["ua"];dynCall_viii=dynCalls["viii"]=wasmExports["va"];dynCall_viiii=dynCalls["viiii"]=wasmExports["wa"];dynCall_v=dynCalls["v"]=wasmExports["xa"];dynCall_iiiiiiii=dynCalls["iiiiiiii"]=wasmExports["ya"];dynCall_iiiji=dynCalls["iiiji"]=wasmExports["za"];dynCall_iiiiiii=dynCalls["iiiiiii"]=wasmExports["Aa"];dynCall_jii=dynCalls["jii"]=wasmExports["Ba"];dynCall_fi=dynCalls["fi"]=wasmExports["Ca"];dynCall_jiji=dynCalls["jiji"]=wasmExports["Da"];dynCall_iidiiii=dynCalls["iidiiii"]=wasmExports["Ea"];dynCall_viiiiii=dynCalls["viiiiii"]=wasmExports["Fa"];dynCall_viiiii=dynCalls["viiiii"]=wasmExports["Ga"];_asyncify_start_unwind=wasmExports["Ha"];_asyncify_stop_unwind=wasmExports["Ia"];_asyncify_start_rewind=wasmExports["Ja"];_asyncify_stop_rewind=wasmExports["Ka"];__indirect_function_table=wasmTable=wasmExports["G"]}var wasmImports;function assignWasmImports(){wasmImports={b:___assert_fail,A:__abort_js,l:__embind_register_bigint,v:__embind_register_bool,t:__embind_register_emval,k:__embind_register_float,f:__embind_register_integer,d:__embind_register_memory_view,u:__embind_register_std_string,i:__embind_register_std_wstring,w:__embind_register_void,m:_emscripten_asm_const_double,c:_emscripten_asm_const_int,h:_emscripten_cancel_main_loop,r:_emscripten_create_audio_context,B:_emscripten_create_wasm_audio_worklet_node,C:_emscripten_create_wasm_audio_worklet_processor_async,g:_emscripten_destroy_audio_context,o:_emscripten_destroy_web_audio_node,e:_emscripten_get_now,x:_emscripten_resize_heap,j:_emscripten_set_main_loop,p:_emscripten_sleep,q:_emscripten_start_wasm_audio_worklet_thread_async,s:_exit,z:_fd_close,y:_fd_seek,n:_fd_write,a:wasmMemory}}function run(){if(ENVIRONMENT_IS_WASM_WORKER){readyPromiseResolve?.(Module);initRuntime();return}preRun();function doRun(){Module["calledRun"]=true;if(ABORT)return;initRuntime();readyPromiseResolve?.(Module);Module["onRuntimeInitialized"]?.();postRun()}if(Module["setStatus"]){Module["setStatus"]("Running...");setTimeout(()=>{setTimeout(()=>Module["setStatus"](""),1);doRun()},1)}else{doRun()}}var wasmExports;if(!ENVIRONMENT_IS_WASM_WORKER){wasmExports=await (createWasm());run()}if(runtimeInitialized){moduleRtn=Module}else{moduleRtn=new Promise((resolve,reject)=>{readyPromiseResolve=resolve;readyPromiseReject=reject})}
;return moduleRtn}})();if(typeof exports==="object"&&typeof module==="object"){module.exports=amyModule;module.exports.default=amyModule}else if(typeof define==="function"&&define["amd"])define([],()=>amyModule);var isWW=globalThis.self?.name=="em-ww";var isNode=globalThis.process?.versions?.node&&globalThis.process?.type!="renderer";if(isNode)isWW=require("worker_threads").workerData==="em-ww";isWW||=!!globalThis.AudioWorkletGlobalScope;isWW&&amyModule();
// amy_connector.js
// helpers for JS to communicate with AMY, including webMIDI

var amy_add_message = null;
var amy_c_api = null;
// Native, not a C binding: RESET_TIMEBASE is an ordinary event, so this is
// just a wire message, and the reset follows the same path as anything else
// sent. Kept as a global function so existing callers keep working.
function amy_reset_sysclock() {
  if (amy_add_message) amy_add_message('S' + AMY.RESET_TIMEBASE + 'Z');
}
var amy_module = null;
var amy_started = false;
var amy_live_start_web = null;
var audio_started = false;
var amy_sysclock = null;
var amy_module = null;
var midiOutputDevice = null;
var midiInputDevice = null;
var amy_audioin_toggle = false;




// Once AMY module is loaded, register its functions and start AMY (not yet audio, you need to click for that)
amyModule().then(async function(am) {
  // Table-driven C API bridge (send_wire, ticks_ms, dump_state, ...) —
  // amy_c_api_bind is defined in amy_c_api.generated.js, concatenated after
  // this file into docs/amy.js (this callback runs long after both load).
  // Exposed on globalThis for hosts like the Godot web export.
  amy_c_api = amy_c_api_bind(am);
  globalThis.amy_c_api = amy_c_api;
  amy_live_start_web = am.cwrap(
    'amy_live_start_web', null, null, {async: true}
  );
  amy_live_start_web_audioin = am.cwrap(
    'amy_live_start_web_audioin', null, null, {async: true}
  );
  amy_live_stop = am.cwrap(
    'amy_live_stop', null,  null, {async: true}
  );
  amy_start_web = am.cwrap(
    'amy_start_web', null, null
  );
  amy_start_web_no_synths = am.cwrap(
    'amy_start_web_no_synths', null, null
  );
  amy_add_message = amy_c_api.send_wire;
  amy_ticks = amy_c_api.sequencer_ticks;
  amy_sysclock = amy_c_api.ticks_ms;
  amy_process_single_midi_byte = amy_c_api.process_single_midi_byte;
  // If Godot bridge is present, let it control startup with config.
  // Otherwise start with defaults (standalone REPL mode).
  if (typeof window !== 'undefined' && window._amy_godot_bridge) {
    window._amy_godot_start_web = amy_start_web;
    window._amy_godot_start_web_no_synths = amy_start_web_no_synths;
  } else {
    amy_start_web();
  }
  amy_module = am;
});


async function amy_js_start() {
  // Don't run this twice
  if(amy_started) return;
  await start_midi();	
  await sleep_ms(200);
  // Start the audio worklet (miniaudio)
  if (amy_audioin_toggle) {
      await amy_live_start_web_audioin();
  } else {
      await amy_live_start_web();    
  }
  await sleep_ms(200);
  amy_started = true;
}



async function setup_midi_devices() {
    var midi_in = document.amyboard_settings.midi_input;
    var midi_out = document.amyboard_settings.midi_output;
    if(WebMidi.inputs.length > midi_in.selectedIndex) {
      if(midiInputDevice != null) midiInputDevice.destroy();
      midiInputDevice = WebMidi.getInputById(WebMidi.inputs[midi_in.selectedIndex].id);
      midiInputDevice.addListener("midimessage", e => {
        for(byte in e.message.data) {
          amy_process_single_midi_byte(e.message.data[byte], 1);
        }
      });
    }
    if(WebMidi.outputs.length > midi_out.selectedIndex) {
      if(midiOutputDevice != null) midiOutputDevice.destroy();
      midiOutputDevice = WebMidi.getOutputById(WebMidi.outputs[midi_out.selectedIndex].id);
    }
}

async function start_midi() {
  function onEnabled() {
    // Populate the dropdowns
    var midi_in = document.amyboard_settings.midi_input;
    var midi_out = document.amyboard_settings.midi_output;

    if(WebMidi.inputs.length>0) {
      midi_in.options.length = 0;
      WebMidi.inputs.forEach(input => {
        midi_in.options[midi_in.options.length] = new Option("MIDI in: " + input.name);
      });
    }

    if(WebMidi.outputs.length>0) {
      midi_out.options.length = 0;
      WebMidi.outputs.forEach(output => {
        midi_out.options[midi_out.options.length] = new Option("MIDI out: "+ output.name);
      });
    }
    // First run setup 
    setup_midi_devices();
  }
  if(typeof WebMidi != 'undefined') {
    if(WebMidi.supported) {
      WebMidi
        .enable({sysex:true})
        .then(onEnabled)
        .catch(err => console.log("MIDI: " + err));
    } else {
      document.getElementById('midi-input-panel').style.display='none';
      document.getElementById('midi-output-panel').style.display='none';
    }
  }
}


async function sleep_ms(ms) {
    await new Promise((r) => setTimeout(r, ms));
}


async function toggle_audioin() {
    if(!amy_started) await sleep_ms(1000);
    await amy_live_stop();
    if (document.getElementById('amy_audioin').checked) {
        amy_audioin_toggle = true;
        await amy_live_start_web_audioin();
    } else {
        amy_audioin_toggle = false;
        await amy_live_start_web();
    }
}


// AUTO-GENERATED by scripts/gen_amy_js_api.py — do not edit by hand.
// Source: amy/__init__.py
(function() {
"use strict";

var AMY_KW_MAP = {
  ticks: {wire: "H", type: "L"},
  osc: {wire: "v", type: "I"},
  wave: {wire: "w", type: "I"},
  note: {wire: "n", type: "F"},
  vel: {wire: "l", type: "F"},
  amp: {wire: "a", type: "C"},
  freq: {wire: "f", type: "C"},
  duty: {wire: "d", type: "C"},
  feedback: {wire: "b", type: "F"},
  reset: {wire: "S", type: "I"},
  phase: {wire: "P", type: "F"},
  sample_offset: {wire: "po", type: "I"},
  fit: {wire: "pF", type: "F"},
  fit_ms: {wire: "pM", type: "F"},
  fit_search: {wire: "pS", type: "I"},
  pan: {wire: "Q", type: "C"},
  client: {wire: "g", type: "I"},
  volume: {wire: "V", type: "F"},
  pitch_bend: {wire: "s", type: "F"},
  filter_freq: {wire: "F", type: "C"},
  resonance: {wire: "R", type: "F"},
  bp0: {wire: "A", type: "L"},
  bp1: {wire: "B", type: "L"},
  eg0: {wire: "A", type: "L"},
  eg1: {wire: "B", type: "L"},
  eg0_type: {wire: "T", type: "I"},
  eg1_type: {wire: "X", type: "I"},
  debug: {wire: "D", type: "I"},
  chained_osc: {wire: "c", type: "I"},
  mod_source: {wire: "L", type: "L"},
  eq: {wire: "x", type: "L"},
  filter_type: {wire: "G", type: "I"},
  ratio: {wire: "I", type: "F"},
  latency_ms: {wire: "N", type: "I"},
  dist_clip: {wire: "GC", type: "I"},
  dist_fold: {wire: "GF", type: "I"},
  dist_crush: {wire: "GH", type: "L"},
  dist_drive: {wire: "GD", type: "C"},
  dist_mix: {wire: "GM", type: "C"},
  algo_source: {wire: "O", type: "L"},
  unload_sample: {wire: "z", type: "L"},
  disk_sample: {wire: "zF", type: "L"},
  algorithm: {wire: "o", type: "I"},
  chorus: {wire: "k", type: "L"},
  reverb: {wire: "h", type: "L"},
  echo: {wire: "M", type: "L"},
  patch: {wire: "K", type: "I"},
  external_channel: {wire: "W", type: "I"},
  portamento: {wire: "m", type: "I"},
  tempo: {wire: "j", type: "F"},
  sequencer_run: {wire: "zY", type: "I"},
  external_midi_sync: {wire: "zC", type: "I"},
  synth: {wire: "i", type: "I"},
  pedal: {wire: "ip", type: "I"},
  synth_flags: {wire: "if", type: "I"},
  num_voices: {wire: "iv", type: "I"},
  oscs_per_voice: {wire: "in", type: "I"},
  synth_level: {wire: "iV", type: "F"},
  to_synth: {wire: "it", type: "I"},
  grab_midi_notes: {wire: "im", type: "I"},
  note_source_channel: {wire: "iM", type: "I"},
  synth_delay: {wire: "id", type: "I"},
  preset: {wire: "p", type: "I"},
  num_partials: {wire: "p", type: "I"},
  start_sample: {wire: "zS", type: "L"},
  stop_sample: {wire: "zO", type: "I"},
  wavetable_ladder: {wire: "zW", type: "L"},
  bus: {wire: "y", type: "I"},
  mode: {wire: "ww", type: "I"},
  midi_cc: {wire: "ic", type: "L"},
  midi_note_cmd: {wire: "io", type: "L"},
  cv_trigger: {wire: "ig", type: "L"},
  note_output: {wire: "iG", type: "L"},
  midi_cc_output: {wire: "iC", type: "L"},
  unison: {wire: "C", type: "L"},
  dx7_scale: {wire: "J", type: "L"},
  fx_lowcut: {wire: "Gf", type: "F"},
  phaser_notches: {wire: "GN", type: "I"},
  patch_string: {wire: "u", type: "S"}
};

var AMY_KW_PRIORITY = {
  ticks: 0,
  osc: 1,
  wave: 2,
  note: 3,
  vel: 4,
  amp: 5,
  freq: 6,
  duty: 7,
  feedback: 8,
  reset: 9,
  phase: 10,
  sample_offset: 11,
  fit: 12,
  fit_ms: 13,
  fit_search: 14,
  pan: 15,
  client: 16,
  volume: 17,
  pitch_bend: 18,
  filter_freq: 19,
  resonance: 20,
  bp0: 21,
  bp1: 22,
  eg0: 23,
  eg1: 24,
  eg0_type: 25,
  eg1_type: 26,
  debug: 27,
  chained_osc: 28,
  mod_source: 29,
  eq: 30,
  filter_type: 31,
  ratio: 32,
  latency_ms: 33,
  dist_clip: 34,
  dist_fold: 35,
  dist_crush: 36,
  dist_drive: 37,
  dist_mix: 38,
  algo_source: 39,
  unload_sample: 40,
  disk_sample: 41,
  algorithm: 42,
  chorus: 43,
  reverb: 44,
  echo: 45,
  patch: 46,
  external_channel: 47,
  portamento: 48,
  tempo: 49,
  sequencer_run: 50,
  external_midi_sync: 51,
  synth: 52,
  pedal: 53,
  synth_flags: 54,
  num_voices: 55,
  oscs_per_voice: 56,
  synth_level: 57,
  to_synth: 58,
  grab_midi_notes: 59,
  note_source_channel: 60,
  synth_delay: 61,
  preset: 62,
  num_partials: 63,
  start_sample: 64,
  stop_sample: 65,
  wavetable_ladder: 66,
  bus: 67,
  mode: 68,
  midi_cc: 69,
  midi_note_cmd: 70,
  cv_trigger: 71,
  note_output: 72,
  midi_cc_output: 73,
  unison: 74,
  dx7_scale: 75,
  fx_lowcut: 76,
  phaser_notches: 77,
  patch_string: 78
};

var AMY_COEF_FIELDS = ["const", "note", "vel", "eg0", "eg1", "mod0", "bend", "ext0", "ext1", "mod1"];

// Superseded coef names, kept working: {old: new}.
var AMY_COEF_ALIASES = {mod: "mod0"};

// --- type handlers (mirror Python's str_of_int, trunc, parse_list_or_comma_string, parse_ctrl_coefs) ---

function _str_of_int(arg) {
  return String(Math.trunc(Number(arg)));
}

function _trunc(number) {
  if (typeof number === "string") {
    if (number.trim() === "") return "";
    number = parseFloat(number);
  }
  if (typeof number === "number") {
    var s = number.toFixed(6);
    s = s.replace(/0+$/, "");
    s = s.replace(/\.$/, "");
    return s;
  }
  return String(number);
}

function _parse_list(obj) {
  if (Array.isArray(obj)) {
    return obj.map(function(v) { return v == null ? "" : String(v); }).join(",");
  }
  return String(obj);
}

function _trim_trailing(arr) {
  var end = arr.length;
  while (end > 0 && arr[end - 1] == null) end--;
  return arr.slice(0, end);
}

function _parse_ctrl_coefs(coefs) {
  if (typeof coefs === "string") {
    return coefs.split(",").map(function(x) { return _trunc(x); }).join(",");
  }
  if (typeof coefs === "number") {
    return _trunc(coefs);
  }
  if (!Array.isArray(coefs) && typeof coefs === "object" && coefs !== null) {
    var list = new Array(AMY_COEF_FIELDS.length).fill(null);
    for (var key in coefs) {
      if (!coefs.hasOwnProperty(key)) continue;
      var name = AMY_COEF_ALIASES.hasOwnProperty(key) ? AMY_COEF_ALIASES[key] : key;
      var idx = AMY_COEF_FIELDS.indexOf(name);
      if (idx < 0) throw new Error("Unknown ctrl_coef field: " + key + ". Valid: " + AMY_COEF_FIELDS.join(", "));
      list[idx] = coefs[key];
    }
    coefs = list;
  }
  if (!Array.isArray(coefs)) {
    return String(coefs);
  }
  coefs = _trim_trailing(coefs);
  return coefs.map(function(v) { return v == null ? "" : _trunc(v); }).join(",");
}

var _ARG_HANDLERS = {
  I: _str_of_int,
  F: _trunc,
  S: String,
  L: _parse_list,
  C: _parse_ctrl_coefs
};

/**
 * Build an AMY wire code string from named parameters.
 *
 *   amy_message({osc: 0, wave: 1, freq: 440})  =>  "v0w1f440Z"
 *   amy_message({synth: 1, patch: 257, num_voices: 6})  =>  "K257i1iv6Z"
 *
 * Control coefficient params (amp, freq, duty, pan, filter_freq) accept:
 *   - A number:  freq: 440
 *   - An array:  freq: [440, 1, null, null, null, null, 1]
 *   - An object: freq: {const: 440, bend: 1}
 */
function amy_message(params) {
  if (!params || typeof params !== "object") {
    throw new Error("amy_message requires an object of parameters");
  }
  var keys = [];
  for (var key in params) {
    if (!params.hasOwnProperty(key)) continue;
    if (!(key in AMY_KW_MAP)) {
      throw new Error("Unknown AMY parameter: " + key);
    }
    var arg = params[key];
    if (arg == null) {
      if (key !== "time" && key !== "sequence") {
        throw new Error("Null value for AMY parameter: " + key);
      }
      continue;
    }
    keys.push(key);
  }
  keys.sort(function(a, b) {
    return (AMY_KW_PRIORITY[a] || 0) - (AMY_KW_PRIORITY[b] || 0);
  });
  var m = "";
  for (var i = 0; i < keys.length; i++) {
    var k = keys[i];
    var mapping = AMY_KW_MAP[k];
    var handler = _ARG_HANDLERS[mapping.type];
    m += mapping.wire + handler(params[k]);
  }
  return m + "Z";
}

/**
 * Build and send an AMY wire code message.
 * Equivalent to Python's amy.send().
 */
function amy_send(params, log) {
  var msg = amy_message(params);
  if (log && typeof amy_add_log_message === "function") {
    amy_add_log_message(msg);
  } else if (typeof amy_add_message === "function") {
    amy_add_message(msg);
  } else {
    console.warn("amy_send: no AMY message handler found (is amy.js loaded?)");
  }
  return msg;
}

// Constants from amy/constants.py (mirrors amy.SINE, amy.FILTER_LPF, etc.)
var AMY = {
  MAX_FILENAME_LEN: 127,
  BLOCK_SIZE_BITS: 8,
  AMY_BLOCK_SIZE: 256,
  AMY_SAMPLE_RATE: 44100,
  PCM_AMY_SAMPLE_RATE: 22050,
  AMY_PCM_TYPE_ROM: 0,
  AMY_PCM_TYPE_FILE: 1,
  AMY_PCM_TYPE_MEMORY: 2,
  AMY_PCM_TYPE_GAMMA: 3,
  PCM_FILE_BUFFER_MULT: 8,
  SAMPLE_FROM_OUTPUT: 1,
  SAMPLE_FROM_AUDIO_IN: 2,
  AMY_DEFAULT_NUM_BUSES: 4,
  AMY_DEFAULT_BUS: 0,
  AMY_MAX_CV_IN: 2,
  AMY_MAX_CV_OUT: 4,
  AMY_MAX_CORES: 2,
  AMY_MAX_CHANNELS: 2,
  AMY_UNISON_MAX: 8,
  AMY_UNISON_MAX_OCTAVES: 4.0,
  AMY_UNISON_GROUPS_MAX: 4,
  AMY_NCHANS: 2,
  AMY_CORES: 1,
  AMY_MIDI_CHANNEL_DRUMS: 10,
  AMY_WIRE_COMMAND_LEN: 256,
  MALLOC_CAP_DEFAULT: 0,
  CHORUS_DEFAULT_LFO_FREQ: 0.5,
  CHORUS_DEFAULT_MOD_DEPTH: 0.5,
  CHORUS_DEFAULT_LEVEL: 0,
  CHORUS_DEFAULT_MAX_DELAY: 512,
  CHORUS_MAX_FEEDBACK: 0.9,
  EQ_CENTER_LOW: 800.0,
  EQ_CENTER_MED: 2500.0,
  EQ_CENTER_HIGH: 7000.0,
  REVERB_DEFAULT_LEVEL: 0,
  REVERB_DEFAULT_LIVENESS: 0.85,
  REVERB_DEFAULT_DAMPING: 0.5,
  REVERB_DEFAULT_XOVER_HZ: 3000.0,
  ECHO_DEFAULT_LEVEL: 0,
  ECHO_DEFAULT_DELAY_MS: 500.0,
  ECHO_DEFAULT_MAX_DELAY_MS: 743.039,
  ECHO_DEFAULT_FEEDBACK: 0,
  ECHO_DEFAULT_FILTER_COEF: 0,
  AMY_SEQUENCER_PPQ: 48,
  DELAY_LINE_LEN: 512,
  CLIP_D: 0.1,
  MAX_VOLUME: 11.0,
  AMP_THRESH: 0.001,
  AMP_THRESH_PLUS: 0.0011,
  SAMPLE_MAX: 32767,
  MAX_ALGO_OPS: 6,
  DEFAULT_NUM_BREAKPOINTS: 8,
  MAX_BREAKPOINTS: 24,
  MAX_BPS: 24,
  MAX_BREAKPOINT_SETS: 2,
  THREAD_USLEEP: 500,
  AMY_BYTES_PER_SAMPLE: 2,
  MAX_VOICES_PER_INSTRUMENT: 32,
  FILT_NUM_DELAYS: 4,
  PHASER_MAX_NOTCHES: 4,
  FILTER_DELAY_WORDS: 9,
  ZERO_HZ_LOG_VAL: -99.0,
  ZERO_LOGFREQ_IN_HZ: 440.0,
  ZERO_MIDI_NOTE: 69,
  MIN_FILTER_LOGFREQ: -2.75,
  NUM_MOD_SOURCES: 2,
  NUM_COMBO_COEFS: 10,
  COEF_MOD: 5,
  MAX_MESSAGE_LEN: 1024,
  MAX_PARAM_LEN: 256,
  FILTER_NONE: 0,
  FILTER_LPF: 1,
  FILTER_BPF: 2,
  FILTER_HPF: 3,
  FILTER_LPF24: 4,
  FILTER_NOTCH: 5,
  FILTER_PHASER: 6,
  DIST_CLIP: 1,
  DIST_FOLD: 2,
  DIST_CRUSH: 4,
  DIST_MAX_DRIVE: 16.0,
  SINE: 0,
  PULSE: 1,
  SAW_DOWN: 2,
  SAW_UP: 3,
  TRIANGLE: 4,
  NOISE: 5,
  KS: 6,
  PCM: 7,
  ALGO: 8,
  PARTIAL: 9,
  BYO_PARTIALS: 10,
  INTERP_PARTIALS: 11,
  AUDIO_IN0: 12,
  AUDIO_IN1: 13,
  AUDIO_EXT0: 14,
  AUDIO_EXT1: 15,
  PCM_LEFT: 17,
  PCM_RIGHT: 18,
  PCM_MIX: 7,
  WAVETABLE: 19,
  SILENT: 20,
  CUSTOM: 21,
  WAVE_OFF: 22,
  NOTE_OUTPUT_OFF: 0,
  NOTE_OUTPUT_CV_GATE: 1,
  NOTE_OUTPUT_MIDI_OUT: 2,
  MODE_NONE: 0,
  PCM_PLAY_STOP: 0,
  PCM_PLAY: 1,
  PCM_LOOP: 2,
  PCM_LOOP_STOP: 3,
  PCM_LOOP_FOREVER: 4,
  SYNTH_OFF: 0,
  SYNTH_AUDIBLE: 1,
  SYNTH_INAUDIBLE: 2,
  SYNTH_IS_NORMAL: 0,
  SYNTH_IS_MOD_SOURCE: 1,
  SYNTH_IS_ALGO_SOURCE: 2,
  SYNTH_IS_CHAINED: 3,
  ENVELOPE_NORMAL: 0,
  ENVELOPE_LINEAR: 1,
  ENVELOPE_DX7: 2,
  ENVELOPE_TRUE_EXPONENTIAL: 3,
  TICKS_TICK: 0,
  TICKS_PERIOD: 1,
  TICKS_TAG: 2,
  RESET_SEQUENCER: 4096,
  RESET_ALL_OSCS: 8192,
  RESET_TIMEBASE: 16384,
  RESET_AMY: 32768,
  RESET_EVENTS: 65536,
  RESET_ALL_NOTES: 131072,
  RESET_SYNTHS: 262144,
  RESET_PATCH: 524288,
  RESET_QUEUE: 1048576,
  SYNTH_FLAGS_NOTES_VIA_MIDI: 1,
  SYNTH_FLAGS_IGNORE_NOTE_OFFS: 2,
  SYNTH_FLAGS_NEGATE_PEDAL: 4,
  SYNTH_FLAGS_NO_NOTE_WARNINGS: 8,
  AMY_OK: 0,
  MOD_SOURCE: 62,
  AMY_BLOCK_US: 5804,
  PCM_STRETCH_GRAINS: 2,
  PCM_STRETCH_GRAIN: 1024,
  PCM_STRETCH_HOP: 512,
  WAVE_KIND_NONE: 0,
  WAVE_KIND_ALGO: 1,
  WAVE_KIND_PCM: 2,
  WAVE_KIND_KS: 3,
  WAVE_KIND_LUT: 4,
  DX7_SCALE_NUM_FIELDS: 7,
  AMY_AUDIO_IS_NONE: 0,
  AMY_AUDIO_IS_I2S: 1,
  AMY_AUDIO_IS_USB_GADGET: 2,
  AMY_AUDIO_IS_MINIAUDIO: 4,
  AMY_MIDI_IS_NONE: 0,
  AMY_MIDI_IS_UART: 1,
  AMY_MIDI_IS_USB_GADGET: 2,
  AMY_MIDI_IS_MACOS: 4,
  AMY_MIDI_IS_WEBMIDI: 8,
  AMYBOARD_LRC: 2,
  AMYBOARD_BCLK: 8,
  AMYBOARD_DOUT: 6,
  AMYBOARD_DIN: 9,
  AMYBOARD_MCLK: 3,
  AMYBOARD_MIDI_OUT_TYPE_A: 14,
  AMYBOARD_MIDI_OUT_TYPE_B: 15,
  AMYBOARD_MIDI_IN: 21,
  AMY_AUDIO_DEVICE_OUT: 0,
  AMY_AUDIO_DEVICE_IN: 1,
  MIDI_MAP_TYPE_ANY: -1,
  MIDI_MAP_TYPE_CC: 0,
  MIDI_MAP_TYPE_NOTE: 1,
  MIDI_MAP_TYPE_CC_OUT: 2,
  MIDI_MAP_CODE_ANY: -1,
  AMY_NUM_MIDI_CHANNELS: 16,
  MIDI_MAP_MAX_TARGETS: 4,
  WAVETABLE_SAMPLES_PER_CYCLE: 256,
  WAVETABLE_LOG2_SAMPLES_PER_CYCLE: 8,
  AMY_WAVETABLE_LADDER_RUNGS: 4,
  PARAM_WAVE: 0,
  PARAM_PRESET: 1,
  PARAM_MIDI_NOTE: 2,
  PARAM_AMP: 3,
  PARAM_DUTY: 13,
  PARAM_FEEDBACK: 23,
  PARAM_FREQ: 24,
  PARAM_VELOCITY: 34,
  PARAM_PHASE: 35,
  PARAM_DETUNE: 36,
  PARAM_PITCH_BEND: 37,
  PARAM_PAN: 38,
  PARAM_FILTER_FREQ: 48,
  PARAM_RATIO: 58,
  PARAM_RESONANCE: 59,
  PARAM_PORTAMENTO: 60,
  PARAM_CHAINED_OSC: 61,
  PARAM_MOD_SOURCE_START: 62,
  PARAM_MOD_SOURCE_END: 64,
  PARAM_FILTER_TYPE: 64,
  PARAM_EQ_L: 65,
  PARAM_EQ_M: 66,
  PARAM_EQ_H: 67,
  PARAM_ALGORITHM: 68,
  PARAM_LATENCY: 69,
  PARAM_TEMPO: 70,
  PARAM_VOLUME: 71,
  PARAM_DIST_CLIP_EN: 72,
  PARAM_DIST_FOLD_EN: 73,
  PARAM_DIST_CRUSH_EN: 74,
  PARAM_DIST_BITS: 75,
  PARAM_DIST_RATE: 76,
  PARAM_DIST_LOGDRIVE: 77,
  PARAM_DIST_MIX: 87,
  PARAM_MODE: 99,
  PARAM_ALGO_SOURCE_START: 100,
  PARAM_ALGO_SOURCE_END: 106,
  PARAM_BP_START: 107,
  PARAM_BP_END: 203,
  PARAM_EG0_TYPE: 204,
  PARAM_EG1_TYPE: 205,
  PARAM_CLONE_OSC: 206,
  PARAM_RESET_OSC: 207,
  PARAM_FREE_OSC: 208,
  PARAM_NOTE_SOURCE_CHANNEL: 209,
  PARAM_ECHO_LEVEL: 210,
  PARAM_ECHO_DELAY_MS: 211,
  PARAM_ECHO_MAX_DELAY_MS: 212,
  PARAM_ECHO_FEEDBACK: 213,
  PARAM_ECHO_FILTER_COEF: 214,
  PARAM_CHORUS_LEVEL: 215,
  PARAM_CHORUS_MAX_DELAY: 216,
  PARAM_CHORUS_LFO_FREQ: 217,
  PARAM_CHORUS_DEPTH: 218,
  PARAM_REVERB_LEVEL: 219,
  PARAM_REVERB_LIVENESS: 220,
  PARAM_REVERB_DAMPING: 221,
  PARAM_REVERB_XOVER_HZ: 222,
  PARAM_BUS_DIST_CLIP_EN: 223,
  PARAM_BUS_DIST_FOLD_EN: 224,
  PARAM_BUS_DIST_CRUSH_EN: 225,
  PARAM_BUS_DIST_DRIVE: 226,
  PARAM_BUS_DIST_BITS: 227,
  PARAM_BUS_DIST_RATE: 228,
  PARAM_BUS_DIST_MIX: 229,
  PARAM_BUS: 230,
  PARAM_SAMPLE_OFFSET: 231,
  PARAM_FIT: 232,
  PARAM_FIT_SEARCH: 233,
  PARAM_UNISON_COUNT: 234,
  PARAM_UNISON_SPACING: 235,
  PARAM_UNISON_OFFSET: 236,
  PARAM_UNISON_BLEND: 237,
  PARAM_UNISON_GROUPS: 238,
  PARAM_UNISON_INTERVAL1: 239,
  PARAM_UNISON_INTERVAL2: 240,
  PARAM_UNISON_INTERVAL3: 241,
  PARAM_UNISON_RANDOM: 242,
  PARAM_DX7_SCALE: 243,
  PARAM_FX_LOWCUT_HZ: 244,
  PARAM_UNISON_FRAME_SPREAD: 245,
  PARAM_NOTE_OUTPUT_NOTE: 246,
  PARAM_NOTE_OUTPUT_VELOCITY: 247,
  PARAM_FIT_MS: 248,
  PARAM_PHASER_NOTCHES: 249,
  PARAM_CHORUS_FEEDBACK: 250,
  PARAM_NO_PARAM: 251
};

if (typeof globalThis !== "undefined") {
  globalThis.amy_message = amy_message;
  globalThis.amy_send = amy_send;
  globalThis.AMY = AMY;
  globalThis.AMY_KW_MAP = AMY_KW_MAP;
  globalThis.AMY_COEF_FIELDS = AMY_COEF_FIELDS;
}

})();
// GENERATED by scripts/gen_amy_c_api.py -- do not edit; edit the table there
// Binds the AMY C API against a loaded emscripten module instance.
// Returns an object with one function per API entry; register it as
// a MicroPython JS module and run AMY_C_API_PY_INSTALL to install the
// canonical amy.<name> entry points (plus legacy tulip.amy_* redirects).
function amy_c_api_bind(am) {
  function _read_cstr(ptr, maxLen) {
    var heap = am.HEAPU8;
    var out = "";
    var end = Math.min(heap.length, ptr + maxLen);
    for (var i = ptr; i < end; i++) {
      var b = heap[i];
      if (b === 0) break;
      out += String.fromCharCode(b);
    }
    return out;
  }
  var api = {};
  api.send_wire = am.cwrap('amy_add_message', null, ['string']);
  api.send_wire_from_sysex = am.cwrap('amy_send_wire_from_sysex', null, ['string']);
  api.ticks_ms = am.cwrap('amy_sysclock', 'number', []);
  api.render_load = am.cwrap('amy_get_render_load', 'number', []);
  api.set_render_load_threshold = am.cwrap('amy_set_render_load_threshold', null, ['number']);
  api._raw_bleep = am.cwrap('amy_bleep', null, ['number']);
  api.bleep = function(start) {
    if (start === undefined) start = 0;
    return api._raw_bleep(start);
  };
  api.sequencer_ticks = am.cwrap('sequencer_ticks', 'number', []);
  api._raw_process_single_midi_byte = am.cwrap('amy_process_single_midi_byte', null, ['number', 'number']);
  api.process_single_midi_byte = function(byte, from_web_or_usb) {
    if (from_web_or_usb === undefined) from_web_or_usb = 1;
    return api._raw_process_single_midi_byte(byte, from_web_or_usb);
  };
  api.set_cv_from_osc = am.cwrap('set_cv_from_osc', null, ['number', 'number']);
  api._raw_pcm_alloc = am.cwrap('amy_pcm_alloc', 'number', ['number', 'number', 'number', 'number', 'number', 'number', 'number']);
  api.pcm_alloc = function(preset, frames, samplerate, channels, midinote, loopstart, loopend) {
    if (samplerate === undefined) samplerate = 44100;
    if (channels === undefined) channels = 1;
    if (midinote === undefined) midinote = 60;
    if (loopstart === undefined) loopstart = 0;
    if (loopend === undefined) loopend = 0;
    return api._raw_pcm_alloc(preset, frames, samplerate, channels, midinote, loopstart, loopend);
  };
  // data: a Uint8Array, an array of byte values, or a typed array of
  // any kind (its bytes are used).
  api.pcm_write = function(data, preset, offset) {
    if (offset === undefined) offset = 0;
    if (ArrayBuffer.isView(data) && !(data instanceof Uint8Array))
      data = new Uint8Array(data.buffer, data.byteOffset, data.byteLength);
    var n = data.length;
    var ptr = am._malloc(n || 1);
    if (!ptr) return -1;
    am.HEAPU8.set(data, ptr);
    var r = am._amy_pcm_write(ptr, n, preset, offset);
    am._free(ptr);
    return r;
  };
  // Drives the C generator; returns wire commands joined by newline
  // ("" if the synth has no state). Keeping the cross-boundary type a
  // plain string avoids JS-array proxying in MicroPython.
  api.get_synth_commands = function(synth, include_fx) {
    if (include_fx === undefined) include_fx = 1;
    var bufferPtr = am._malloc(1024);
    if (!bufferPtr) return "";
    var lines = [];
    var state = 0;
    var iterations = 0;
    try {
      do {
        state = am._yield_synth_commands(synth, bufferPtr, 1024, include_fx ? 1 : 0, state);
        var wire = _read_cstr(bufferPtr, 1024).trim();
        if (wire) lines.push(wire);
        if (++iterations >= 500) break;
      } while (state != 0);
    } finally {
      am._free(bufferPtr);
    }
    return lines.join('\n');
  };
  api.dump_state = function() {
    var lenPtr = am._malloc(4);
    if (!lenPtr) return "";
    var strPtr = am._amy_dump_state_to_string(lenPtr);
    var out = "";
    if (strPtr) {
      var len = new DataView(am.HEAPU8.buffer).getInt32(lenPtr, true);
      out = _read_cstr(strPtr, len + 1);
      am._free(strPtr);
    }
    am._free(lenPtr);
    return out;
  };
  api.get_output_buffer = function() {
    var ptr = api._buf_get_output_buffer || (api._buf_get_output_buffer = am._malloc(1024));
    var n = am._amy_get_output_buffer(ptr);
    if (!n) return null;
    return am.HEAPU8.slice(ptr, ptr + n);
  };
  api.get_input_buffer = function() {
    var ptr = api._buf_get_input_buffer || (api._buf_get_input_buffer = am._malloc(1024));
    var n = am._amy_get_input_buffer(ptr);
    if (!n) return null;
    return am.HEAPU8.slice(ptr, ptr + n);
  };
  return api;
}

// Run this in MicroPython after registerJsModule("amy_c_api_js", api).
var AMY_C_API_PY_INSTALL = 'import amy, tulip\nimport amy_c_api_js as _acj\namy._send_wire = _acj.send_wire\ntulip.amy_send = _acj.send_wire\namy._send_wire_from_sysex = _acj.send_wire_from_sysex\ntulip.amy_send_wire_from_sysex = _acj.send_wire_from_sysex\namy._ticks_ms = _acj.ticks_ms\ntulip.amy_ticks_ms = _acj.ticks_ms\namy._render_load = _acj.render_load\ntulip.amy_render_load = _acj.render_load\namy._set_render_load_threshold = _acj.set_render_load_threshold\ntulip.amy_set_render_load_threshold = _acj.set_render_load_threshold\namy._bleep = _acj.bleep\ntulip.amy_bleep = _acj.bleep\namy._sequencer_ticks = _acj.sequencer_ticks\ntulip.amy_sequencer_ticks = _acj.sequencer_ticks\namy._process_single_midi_byte = _acj.process_single_midi_byte\ntulip.amy_process_single_midi_byte = _acj.process_single_midi_byte\namy._set_cv_from_osc = _acj.set_cv_from_osc\ntulip.amy_set_cv_from_osc = _acj.set_cv_from_osc\namy._pcm_alloc = _acj.pcm_alloc\ntulip.amy_pcm_alloc = _acj.pcm_alloc\namy._pcm_write = _acj.pcm_write\ntulip.amy_pcm_write = _acj.pcm_write\namy._get_synth_commands = lambda synth, include_fx=True: [c for c in _acj.get_synth_commands(synth, include_fx).split(\'\\n\') if c]\ntulip.amy_get_synth_commands = amy._get_synth_commands\namy._dump_state = _acj.dump_state\ntulip.amy_dump_state = _acj.dump_state\namy._get_output_buffer = _acj.get_output_buffer\ntulip.amy_get_output_buffer = _acj.get_output_buffer\namy._get_input_buffer = _acj.get_input_buffer\ntulip.amy_get_input_buffer = _acj.get_input_buffer';
