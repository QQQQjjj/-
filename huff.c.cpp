#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define BYTE_RANGE      256
#define MAX_FILENAME    256
#define BUF_SIZE        4096
#define MAX_PATH_LEN    512
#define MAX_FILE_NUM    10

#define SUCCESS         0
#define ERR_FILE_OPEN   -1
#define ERR_MEM_ALLOC   -2
#define ERR_EMPTY_FILE  -3

#define SINGLE_COMP_FILE "single.dat"
#define MULTI_COMP_FILE  "multi.dat"

#pragma pack(1)
typedef struct FileInfo {
	char name[MAX_FILENAME];
	unsigned long long size;
	int lastBit;
} FileInfo;
typedef struct MultiHead {
	int fileCount;
} MultiHead;
#pragma pack()

typedef struct HuffNode {
	unsigned char ch;
	unsigned long weight;
	int parent, lchild, rchild;
} HuffNode;

typedef struct {
	char code[BYTE_RANGE];
	int len;
} HuffCode;

HuffNode*  huffTree = NULL;
HuffCode   huffCode[BYTE_RANGE];

void PrintSplitLine(void) {
	printf("----------------------------------------\n");
}

void FreeTree(void) {
	if (huffTree) {
		free(huffTree);
		huffTree = NULL;
	}
}

void InitHuffTree(unsigned long freq[], int leafNum) {
	FreeTree();
	if (leafNum <= 0) return;
	int total = 2 * leafNum - 1;
	huffTree = (HuffNode*)malloc(total * sizeof(HuffNode));
	if (!huffTree) return;
	
	for (int i = 0; i < total; i++) {
		huffTree[i].parent = -1;
		huffTree[i].lchild = -1;
		huffTree[i].rchild = -1;
		huffTree[i].weight = 0;
		huffTree[i].ch = 0;
	}
	
	int idx = 0;
	for (int i = 0; i < BYTE_RANGE; i++) {
		if (freq[i] > 0) {
			huffTree[idx].ch = (unsigned char)i;
			huffTree[idx].weight = freq[i];
			idx++;
		}
	}
	
	for (int i = leafNum; i < total; i++) {
		unsigned long min1 = 0xFFFFFFFFUL, min2 = 0xFFFFFFFFUL;
		int i1 = -1, i2 = -1;
		for (int j = 0; j < i; j++) {
			if (huffTree[j].parent == -1) {
				if (huffTree[j].weight < min1) {
					min2 = min1; i2 = i1;
					min1 = huffTree[j].weight; i1 = j;
				} else if (huffTree[j].weight < min2) {
					min2 = huffTree[j].weight; i2 = j;
				}
			}
		}
		huffTree[i1].parent = i;
		huffTree[i2].parent = i;
		huffTree[i].lchild = i1;
		huffTree[i].rchild = i2;
		huffTree[i].weight = min1 + min2;
	}
}

void CreateHuffCode(int leafNum) {
	memset(huffCode, 0, sizeof(huffCode));
	for (int i = 0; i < leafNum; i++) {
		int cur = i;
		int p = huffTree[cur].parent;
		int len = 0;
		char tmp[BYTE_RANGE] = {0};
		
		while (p != -1) {
			tmp[len++] = (huffTree[p].lchild == cur) ? '0' : '1';
			cur = p;
			p = huffTree[cur].parent;
		}
		
		unsigned char ch = huffTree[i].ch;
		huffCode[ch].len = len;
		for (int k = 0; k < len; k++) {
			huffCode[ch].code[k] = tmp[len - 1 - k];
		}
	}
}

void CountFreq(FILE* fp, unsigned long freq[], unsigned long long *fileSize) {
	memset(freq, 0, sizeof(unsigned long) * BYTE_RANGE);
	unsigned char buf[BUF_SIZE];
	int n;
	*fileSize = 0;
	while ((n = fread(buf, 1, BUF_SIZE, fp)) > 0) {
		*fileSize += n;
		for (int i = 0; i < n; i++) {
			freq[buf[i]]++;
		}
	}
	rewind(fp);
}

// 【关键修复】压缩核心：先算lastBit，再一次性顺序写入，全程不fseek
int SingleCompressCore(FILE* src, FILE* dst, const char* fileName) {
	unsigned long freq[BYTE_RANGE] = {0};
	unsigned long long fileSize;
	CountFreq(src, freq, &fileSize);
	
	int leaf = 0;
	for (int i = 0; i < BYTE_RANGE; i++) {
		if (freq[i] > 0) leaf++;
	}
	if (leaf == 0) return ERR_EMPTY_FILE;
	
	InitHuffTree(freq, leaf);
	CreateHuffCode(leaf);
	
	FileInfo info = {0};
	memset(info.name, 0, MAX_FILENAME);
	strncpy(info.name, fileName, MAX_FILENAME - 1);
	info.size = fileSize;
	info.lastBit = 0;
	
	// 第一遍：只计算lastBit，不写入数据
	unsigned char outByte = 0;
	int bitCnt = 0;
	unsigned char buf[BUF_SIZE];
	int n;
	rewind(src);
	while ((n = fread(buf, 1, BUF_SIZE, src)) > 0) {
		for (int i = 0; i < n; i++) {
			unsigned char c = buf[i];
			char* code = huffCode[c].code;
			int codeLen = huffCode[c].len;
			for (int j = 0; j < codeLen; j++) {
				outByte <<= 1;
				if (code[j] == '1') outByte |= 1;
				bitCnt++;
				if (bitCnt == 8) {
					outByte = 0;
					bitCnt = 0;
				}
			}
		}
	}
	info.lastBit = bitCnt;
	
	// 第二遍：顺序写入FileInfo + 频率表 + 数据，全程不回溯
	fwrite(&info, sizeof(FileInfo), 1, dst);
	fwrite(freq, sizeof(unsigned long), BYTE_RANGE, dst);
	
	outByte = 0;
	bitCnt = 0;
	rewind(src);
	while ((n = fread(buf, 1, BUF_SIZE, src)) > 0) {
		for (int i = 0; i < n; i++) {
			unsigned char c = buf[i];
			char* code = huffCode[c].code;
			int codeLen = huffCode[c].len;
			for (int j = 0; j < codeLen; j++) {
				outByte <<= 1;
				if (code[j] == '1') outByte |= 1;
				bitCnt++;
				if (bitCnt == 8) {
					fputc(outByte, dst);
					outByte = 0;
					bitCnt = 0;
				}
			}
		}
	}
	if (bitCnt > 0) {
		outByte <<= (8 - bitCnt);
		fputc(outByte, dst);
	}
	
	FreeTree();
	return SUCCESS;
}

// 解压核心：和单文件逻辑完全一致，解码后自动对齐指针
int DecompressCore(FILE* src, FILE* dst, const FileInfo* info) {
	unsigned long freq[BYTE_RANGE] = {0};
	fread(freq, sizeof(unsigned long), BYTE_RANGE, src);
	
	int leaf = 0;
	for (int i = 0; i < BYTE_RANGE; i++) {
		if (freq[i] > 0) leaf++;
	}
	if (leaf == 0) return ERR_EMPTY_FILE;
	
	InitHuffTree(freq, leaf);
	int total = 2 * leaf - 1;
	int curNode = total - 1;
	unsigned char ch;
	unsigned long long writeCnt = 0;
	
	while (fread(&ch, 1, 1, src) == 1 && writeCnt < info->size) {
		int maxBit = 8;
		if (writeCnt + 8 >= info->size && info->lastBit != 0) {
			maxBit = info->lastBit;
		}
		for (int b = 7; b >= 8 - maxBit && writeCnt < info->size; b--) {
			int bit = (ch >> b) & 1;
			curNode = (bit == 0) ? huffTree[curNode].lchild : huffTree[curNode].rchild;
			
			if (huffTree[curNode].lchild == -1 && huffTree[curNode].rchild == -1) {
				if(dst != NULL)
					fputc(huffTree[curNode].ch, dst);
				writeCnt++;
				curNode = total - 1;
			}
		}
	}
	
	// 跳过当前文件剩余所有字节，对齐下一个文件头
	long current = ftell(src);
	fseek(src, 0, SEEK_END);
	long totalLen = ftell(src);
	fseek(src, current, SEEK_SET);
	fseek(src, totalLen - current, SEEK_CUR);
	
	FreeTree();
	return SUCCESS;
}

int SingleDecompressCore(FILE* src, FILE* dst) {
	FileInfo info = {0};
	fread(&info, sizeof(FileInfo), 1, src);
	return DecompressCore(src, dst, &info);
}

void ClearInput() {
	while (getchar() != '\n');
}

void GetFileNameFromPath(const char* path, char* name) {
	const char* p = strrchr(path, '\\');
	if (!p) p = strrchr(path, '/');
	if (p)
		strcpy(name, p + 1);
	else
		strcpy(name, path);
}

void DoSingleCompress() {
	PrintSplitLine();
	printf("===== 单文件压缩 =====\n");
	char path[MAX_PATH_LEN] = {0};
	printf("输入源文件路径: ");
	fgets(path, MAX_PATH_LEN, stdin);
	size_t len = strlen(path);
	if (len > 0 && path[len - 1] == '\n')
		path[len - 1] = '\0';
	
	FILE* fIn = fopen(path, "rb");
	FILE* fOut = fopen(SINGLE_COMP_FILE, "wb");
	if (!fIn || !fOut) {
		printf("文件打开失败!\n");
		if(fIn) fclose(fIn);
		if(fOut) fclose(fOut);
		return;
	}
	
	char fileName[MAX_FILENAME] = {0};
	GetFileNameFromPath(path, fileName);
	
	if (SingleCompressCore(fIn, fOut, fileName) == SUCCESS)
		printf("压缩成功 -> %s\n", SINGLE_COMP_FILE);
	else
		printf("压缩失败!\n");
	
	fclose(fIn);
	fclose(fOut);
}

void DoSingleDecompress() {
	PrintSplitLine();
	printf("===== 单文件解压 =====\n");
	char path[MAX_PATH_LEN] = {0};
	printf("压缩包路径(回车默认%s): ", SINGLE_COMP_FILE);
	fgets(path, MAX_PATH_LEN, stdin);
	size_t len = strlen(path);
	if (len > 0 && path[len - 1] == '\n')
		path[len - 1] = '\0';
	if (len == 0)
		strcpy(path, SINGLE_COMP_FILE);
	
	FILE* fIn = fopen(path, "rb");
	if (!fIn) {
		printf("未找到压缩包!\n");
		return;
	}
	
	FileInfo tmpInfo;
	fread(&tmpInfo, sizeof(FileInfo), 1, fIn);
	fseek(fIn, 0, SEEK_SET);
	printf("将解压为: %s\n", tmpInfo.name);
	
	FILE* fOut = fopen(tmpInfo.name, "wb");
	if (!fOut) {
		printf("创建输出文件失败!\n");
		fclose(fIn);
		return;
	}
	
	if (SingleDecompressCore(fIn, fOut) == SUCCESS)
		printf("解压成功!\n");
	else
		printf("解压失败!\n");
	
	fclose(fIn);
	fclose(fOut);
}

void DoMultiCompress() {
	PrintSplitLine();
	printf("===== 多文件压缩 =====\n");
	int fileCnt = 0;
	printf("请输入文件数量(1~%d): ", MAX_FILE_NUM);
	scanf("%d", &fileCnt);
	ClearInput();
	
	if (fileCnt < 1 || fileCnt > MAX_FILE_NUM) {
		printf("数量超出范围!\n");
		return;
	}
	
	FILE* fOut = fopen(MULTI_COMP_FILE, "wb");
	if (!fOut) {
		printf("创建多文件压缩包失败!\n");
		return;
	}
	
	MultiHead mHead = {fileCnt};
	fwrite(&mHead, sizeof(MultiHead), 1, fOut);
	
	for (int i = 0; i < fileCnt; i++) {
		char path[MAX_PATH_LEN] = {0};
		printf("请输入第 %d 个文件路径: ", i + 1);
		fgets(path, MAX_PATH_LEN, stdin);
		size_t len = strlen(path);
		if (len > 0 && path[len - 1] == '\n')
			path[len - 1] = '\0';
		if (len == 0) {
			printf("路径为空，跳过该文件\n");
			continue;
		}
		
		FILE* fIn = fopen(path, "rb");
		if (!fIn) {
			printf("文件打开失败，跳过\n");
			continue;
		}
		
		char fileName[MAX_FILENAME] = {0};
		GetFileNameFromPath(path, fileName);
		SingleCompressCore(fIn, fOut, fileName);
		fclose(fIn);
	}
	
	fclose(fOut);
	printf("多文件压缩完成 -> %s\n", MULTI_COMP_FILE);
}

void DoMultiDecompress() {
	PrintSplitLine();
	printf("===== 多文件解压 =====\n");
	char path[MAX_PATH_LEN] = {0};
	printf("压缩包路径(回车默认%s): ", MULTI_COMP_FILE);
	fgets(path, MAX_PATH_LEN, stdin);
	size_t len = strlen(path);
	if (len > 0 && path[len - 1] == '\n')
		path[len - 1] = '\0';
	if (len == 0)
		strcpy(path, MULTI_COMP_FILE);
	
	FILE* fIn = fopen(path, "rb");
	if (!fIn) {
		printf("未找到压缩包!\n");
		return;
	}
	
	MultiHead mHead;
	fread(&mHead, sizeof(MultiHead), 1, fIn);
	printf("检测到共 %d 个文件，开始解压\n", mHead.fileCount);
	
	for (int i = 0; i < mHead.fileCount; i++) {
		FileInfo info;
		fread(&info, sizeof(FileInfo), 1, fIn);
		printf("正在解压第 %d 个文件: %s\n", i + 1, info.name);
		
		FILE* fOut = fopen(info.name, "wb");
		if (!fOut) {
			printf("创建文件失败，跳过\n");
			DecompressCore(fIn, NULL, &info);
			printf("第 %d 个文件已跳过\n", i + 1);
			continue;
		}
		
		if (DecompressCore(fIn, fOut, &info) == SUCCESS)
			printf("第 %d 个文件解压成功\n", i + 1);
		else
			printf("第 %d 个文件解压失败\n", i + 1);
		
		fclose(fOut);
	}
	
	fclose(fIn);
	printf("全部文件解压完毕!\n");
}

int main() {
	int opt;
	while (1) {
		PrintSplitLine();
		printf("1. 单文件压缩\n");
		printf("2. 单文件解压\n");
		printf("3. 多文件压缩\n");
		printf("4. 多文件解压\n");
		printf("0. 退出程序\n");
		PrintSplitLine();
		printf("请选择功能编号: ");
		
		if (scanf("%d", &opt) != 1) {
			ClearInput();
			printf("输入非法，请重新选择\n");
			continue;
		}
		ClearInput();
		
		switch (opt) {
			case 1: DoSingleCompress(); break;
			case 2: DoSingleDecompress(); break;
			case 3: DoMultiCompress(); break;
			case 4: DoMultiDecompress(); break;
			case 0: printf("程序正常退出\n"); return 0;
			default: printf("无效选项!\n"); break;
		}
		
		printf("\n按回车键返回主菜单...");
		ClearInput();
	}
	return 0;
}
