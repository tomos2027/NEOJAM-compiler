// Copyright 2014-2024 the IchigoJam authors. All rights reserved. MIT license.
// ホストビルド用 WS.LED スタブ (実機のPIO制御は不要)

#define TOKEN_LOG 1000

void extension_init() {
}

int extension_parse() { // if match ret code else ret 0
	return 0;
}

int extension_command(int token) { // if match ret 1
	(void)token;
	return 0;
}
