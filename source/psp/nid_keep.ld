SECTIONS
{
	.sceStub.text : { KEEP(*(.sceStub.text)) }
	.rodata.sceNid : { KEEP(*(.rodata.sceNid)) }
}
INSERT AFTER .text;
