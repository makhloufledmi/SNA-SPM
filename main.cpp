#include <stdio.h>

#ifdef _WIN32
#include <windows.h>
#include <psapi.h>
#if defined(_MSC_VER) || defined(__BORLANDC__)
#pragma comment(lib, "psapi.lib")
#endif
#else
#include <sys/resource.h>
#endif

#include <iostream>
#include <fstream>
#include <vector>
#include <sstream>
#include <string>
#include <time.h>
#include <unordered_map>
#include <unordered_set>
#include <algorithm>
#include <cmath>
#include <cstring>

using namespace std;
int **bf;
int bf_cursor;
int bf_size;
int bf_col;
int bf_currentSize;
int bf_maxCols;

int numOfFItem;
int Min_Support;

// Type definitions
using Itemset = vector<int>;
using Sequence = vector<Itemset>;
using Database = vector<Sequence>;

struct Item {
    int index;
    int num;
};

vector<Item> item;

struct NodeListTreeNode
{
	int label;
	NodeListTreeNode* firstChild;
	NodeListTreeNode* next;
	int iExtension;
	int support;
	int NLStartinBf;
	int NLLength;
	int NLCol;
};

struct PPCTreeNode
{
	int label;
	PPCTreeNode* firstChild;
	PPCTreeNode* rightSibling;
	PPCTreeNode* labelSibling;
	PPCTreeNode* father;
	int event;
	int count;
	int foreIndex;
	int backIndex;
};

// Flat arrays for PPC head-table nodes (Optimization 2)
int *ppcFore;
int *ppcBack;
int *ppcEvent;
int *ppcCount;
int *headTableStart;
int totalPPCNodes;

void showMemoryInfo(void)
{
#ifdef _WIN32
    HANDLE handle = GetCurrentProcess();
    PROCESS_MEMORY_COUNTERS pmc;
    GetProcessMemoryInfo(handle, &pmc, sizeof(pmc));
    cout << pmc.PeakWorkingSetSize / 1000 << endl;
#else
    struct rusage usage;
    getrusage(RUSAGE_SELF, &usage);
    cout << usage.ru_maxrss << endl;
#endif
}

FILE *out;
int dump;
int *result;
int *resultExt;
int resultLen = 0;
int resultCount = 0;
long nlLenSum = 0;
int nbNoFreq = 0;

int comp(const void *a, const void *b)
{
	return (*(Item *)b).num - (*(Item *)a).num;
}

PPCTreeNode ppcRoot;
NodeListTreeNode nlRoot;
PPCTreeNode **headTable;
int *headTableLen;
int *itemsetCount;
int nlNodeCount = 0;

// Optimization 3: Dynamic buffer growth
void ensureBfSpace(int needed)
{
	if (bf_cursor + needed <= bf_currentSize)
		return;
	bf_col++;
	if (bf_col >= bf_maxCols) {
		int newMax = bf_maxCols * 2;
		int **newBf = new int*[newMax];
		memcpy(newBf, bf, sizeof(int*) * bf_maxCols);
		delete[] bf;
		bf = newBf;
		bf_maxCols = newMax;
	}
	bf_cursor = 0;
	bf_currentSize = bf_size > needed * 4 ? bf_size : needed * 4;
	bf[bf_col] = new int[bf_currentSize];
}

void buildTree(Database& db, unordered_map<int, int> itemNumMap, const unordered_map<int, int>& supportMap)
{
    for (const auto& seq : db) {
        int event = 0;
        PPCTreeNode *curRoot = &(ppcRoot);
        for (auto itemset : seq) {
            itemset.erase(
                remove_if(itemset.begin(), itemset.end(), [&](int item) {
                    return supportMap.at(item) < Min_Support;
                }),
                itemset.end()
            );
            ++event;

            int curPos = 0;
            int tLen = itemset.size();
            PPCTreeNode *rightSibling = NULL;
            while (curPos != tLen)
            {
                PPCTreeNode *child = curRoot->firstChild;
                while (child != NULL)
                {
                    if (item[child->label].index == itemset[curPos] && child->event == event)
                    {
                        curPos++;
                        child->count++;
                        curRoot = child;
                        break;
                    }
                    if (child->rightSibling == NULL)
                    {
                        rightSibling = child;
                        child = NULL;
                        break;
                    }
                    child = child->rightSibling;
                }
                if (child == NULL) break;
            }
            for (int j = curPos; j < tLen; j++)
            {
                PPCTreeNode *ppcNode = new PPCTreeNode;
                ppcNode->label = itemNumMap[itemset[j]];
                if (rightSibling != NULL)
                {
                    rightSibling->rightSibling = ppcNode;
                    rightSibling = NULL;
                }
                else
                {
                    curRoot->firstChild = ppcNode;
                }
                ppcNode->rightSibling = NULL;
                ppcNode->firstChild = NULL;
                ppcNode->father = curRoot;
                ppcNode->labelSibling = NULL;
                ppcNode->event = event;
                ppcNode->count = 1;
                curRoot = ppcNode;
            }
        }
    }

    ppcRoot.label = -1;
    headTable = new PPCTreeNode*[numOfFItem];
	memset(headTable, 0, sizeof(PPCTreeNode*) * numOfFItem);
	headTableLen = new int[numOfFItem];
	memset(headTableLen, 0, sizeof(int) * numOfFItem);
	PPCTreeNode **tempHead = new PPCTreeNode*[numOfFItem];

	itemsetCount = new int[(numOfFItem - 1) * numOfFItem / 2];
	memset(itemsetCount, 0, sizeof(int) * (numOfFItem - 1) * numOfFItem / 2);

	PPCTreeNode *root = ppcRoot.firstChild;
	int pre = 0, last = 0;
	while (root != NULL)
	{
		pre++;
		root->foreIndex = pre;

		if (headTable[root->label] == NULL)
		{
			headTable[root->label] = root;
			tempHead[root->label] = root;
		}
		else
		{
			tempHead[root->label]->labelSibling = root;
			tempHead[root->label] = root;
		}
		headTableLen[root->label]++;

		if (root->firstChild != NULL)
			root = root->firstChild;
		else
		{
			root->backIndex = last;
			last++;
			if (root->rightSibling != NULL)
				root = root->rightSibling;
			else
			{
				root = root->father;
				while (root != NULL)
				{
					root->backIndex = last;
					last++;
					if (root->rightSibling != NULL)
					{
						root = root->rightSibling;
						break;
					}
					root = root->father;
				}
			}
		}
	}
	delete[] tempHead;

	// Optimization 2: Build flat arrays from head-table linked lists
	totalPPCNodes = 0;
	for (int t = 0; t < numOfFItem; t++)
		totalPPCNodes += headTableLen[t];

	ppcFore = new int[totalPPCNodes];
	ppcBack = new int[totalPPCNodes];
	ppcEvent = new int[totalPPCNodes];
	ppcCount = new int[totalPPCNodes];
	headTableStart = new int[numOfFItem + 1];

	int offset = 0;
	for (int t = numOfFItem - 1; t >= 0; t--)
	{
		headTableStart[t] = offset;
		PPCTreeNode *ni = headTable[t];
		while (ni != NULL)
		{
			ppcFore[offset] = ni->foreIndex;
			ppcBack[offset] = ni->backIndex;
			ppcEvent[offset] = ni->event;
			ppcCount[offset] = ni->count;
			offset++;
			ni = ni->labelSibling;
		}
	}
	headTableStart[numOfFItem] = offset;
}


void initializeTree()
{
	NodeListTreeNode *lastChild = NULL;
	for (int t = numOfFItem - 1; t >= 0; t--)
	{
		int htLen = headTableLen[t];
		// Optimization 3: use ensureBfSpace with right-sized estimate
		ensureBfSpace(htLen * 4);

		NodeListTreeNode *nlNode = new NodeListTreeNode;
		nlNode->label = t;
		nlNode->support = 0;
		nlNode->NLStartinBf = bf_cursor;
		nlNode->NLLength = 0;
		nlNode->NLCol = bf_col;
		nlNode->firstChild = NULL;
		nlNode->next = NULL;

		// Optimization 2: use flat arrays instead of linked-list traversal
		int start = headTableStart[t];
		int end = headTableStart[t] + htLen;
		int prevFI = -1, prevBI = -1;

		// Optimization 4: cache bf array reference
		int *bfOut = bf[bf_col];

		for (int k = start; k < end; k++)
		{
			if (prevFI > ppcFore[k] || prevBI < ppcBack[k])
			{
				nlNode->support += ppcCount[k];
				prevFI = ppcFore[k];
				prevBI = ppcBack[k];
			}
			bfOut[bf_cursor++] = ppcFore[k];
			bfOut[bf_cursor++] = ppcBack[k];
			bfOut[bf_cursor++] = ppcEvent[k];
			bfOut[bf_cursor++] = ppcCount[k];
			nlNode->NLLength++;
		}

		if (nlRoot.firstChild == NULL)
		{
			nlRoot.firstChild = nlNode;
			lastChild = nlNode;
		}
		else
		{
			lastChild->next = nlNode;
			lastChild = nlNode;
		}
	}
}

// Optimization 1: Gating/pruning removed (confirmed 0 nodes pruned — pure overhead)
// Optimization 4: Cached array references in join loops
// Optimization 6: Buffer space sized by nj (output bounded by nj entries)

NodeListTreeNode *isk_itemSeqExt(NodeListTreeNode* ni, NodeListTreeNode* nj, int level, NodeListTreeNode *lastChild)
{
	// Optimization 6: output bounded by nj entries, not ni
	ensureBfSpace(nj->NLLength * 4);

	NodeListTreeNode *nlNode = new NodeListTreeNode;
	nlNode->support = 0;
	nlNode->NLStartinBf = bf_cursor;
	nlNode->NLCol = bf_col;
	nlNode->NLLength = 0;

	int cursor_i = ni->NLStartinBf;
	int cursor_j = nj->NLStartinBf;
	int col_i = ni->NLCol;
	int col_j = nj->NLCol;
	int last_cur = -1;
	int prevFI = -1, prevBI = -1;

	int end_i = ni->NLStartinBf + ni->NLLength * 4;
	int end_j = nj->NLStartinBf + nj->NLLength * 4;

	// Optimization 4: cache array references
	const int *bfi = bf[col_i];
	const int *bfj = bf[col_j];
	int *bfOut = bf[bf_col];

	while (cursor_i < end_i && cursor_j < end_j)
	{
		if (bfi[cursor_i] < bfj[cursor_j] && bfi[cursor_i + 1] > bfj[cursor_j + 1] && bfi[cursor_i + 2] < bfj[cursor_j + 2])
		{
			if (last_cur == cursor_j)
			{
				bfOut[bf_cursor - 1] += bfj[cursor_j + 3];
			}
			else
			{
				bfOut[bf_cursor++] = bfj[cursor_j];
				bfOut[bf_cursor++] = bfj[cursor_j + 1];
				bfOut[bf_cursor++] = bfj[cursor_j + 2];
				bfOut[bf_cursor++] = bfj[cursor_j + 3];
				nlNode->NLLength++;
			}
			if (prevFI > bfj[cursor_j] || prevBI < bfj[cursor_j + 1])
			{
				nlNode->support += bfj[cursor_j + 3];
				prevFI = bfj[cursor_j];
				prevBI = bfj[cursor_j + 1];
			}

			last_cur = cursor_j;
			cursor_j += 4;
		}
		else if (bfi[cursor_i] > bfj[cursor_j])
		{
			cursor_j += 4;
		}
		else if (bfi[cursor_i + 1] < bfj[cursor_j + 1])
		{
			cursor_i += 4;
		}
		else
		{
			cursor_j += 4;
		}
	}

	if (nlNode->support >= Min_Support)
	{
		nlNode->label = nj->label;
		nlNode->firstChild = NULL;
		nlNode->next = NULL;
		nlNode->iExtension = 0;
		if (ni->firstChild == NULL)
		{
			ni->firstChild = nlNode;
			lastChild = nlNode;
		}
		else
		{
			lastChild->next = nlNode;
			lastChild = nlNode;
		}
		return lastChild;
	}
	else
	{
		nbNoFreq++;
		bf_cursor = nlNode->NLStartinBf;
		delete nlNode;
	}
	return lastChild;
}

NodeListTreeNode *isk_itemExt(NodeListTreeNode* ni, NodeListTreeNode* nj, int level, NodeListTreeNode *lastChild)
{
	if (item[ni->label].num > item[nj->label].num)
		return lastChild;

	// Optimization 6: output bounded by nj entries, not ni
	ensureBfSpace(nj->NLLength * 4);

	NodeListTreeNode *nlNode = new NodeListTreeNode;
	nlNode->support = 0;
	nlNode->NLStartinBf = bf_cursor;
	nlNode->NLCol = bf_col;
	nlNode->NLLength = 0;

	int cursor_i = ni->NLStartinBf;
	int cursor_j = nj->NLStartinBf;
	int col_i = ni->NLCol;
	int col_j = nj->NLCol;
	int last_cur = -1;
	int prevFI = -1, prevBI = -1;

	int end_i = ni->NLStartinBf + ni->NLLength * 4;
	int end_j = nj->NLStartinBf + nj->NLLength * 4;

	// Optimization 4: cache array references
	const int *bfi = bf[col_i];
	const int *bfj = bf[col_j];
	int *bfOut = bf[bf_col];

	while (cursor_i < end_i && cursor_j < end_j)
	{
		if (bfi[cursor_i] < bfj[cursor_j] && bfi[cursor_i + 1] > bfj[cursor_j + 1] && bfi[cursor_i + 2] == bfj[cursor_j + 2])
		{
			if (last_cur == cursor_j)
			{
				bfOut[bf_cursor - 1] += bfj[cursor_j + 3];
			}
			else
			{
				bfOut[bf_cursor++] = bfj[cursor_j];
				bfOut[bf_cursor++] = bfj[cursor_j + 1];
				bfOut[bf_cursor++] = bfj[cursor_j + 2];
				bfOut[bf_cursor++] = bfj[cursor_j + 3];
				nlNode->NLLength++;
			}
			if (prevFI > bfj[cursor_j] || prevBI < bfj[cursor_j + 1])
			{
				nlNode->support += bfj[cursor_j + 3];
				prevFI = bfj[cursor_j];
				prevBI = bfj[cursor_j + 1];
			}

			last_cur = cursor_j;
			cursor_j += 4;
		}
		else if (bfi[cursor_i] > bfj[cursor_j])
		{
			cursor_j += 4;
		}
		else if (bfi[cursor_i + 1] < bfj[cursor_j + 1])
		{
			cursor_i += 4;
		}
		else
		{
			cursor_i += 4;
		}
	}

	if (nlNode->support >= Min_Support)
	{
		nlNode->label = nj->label;
		nlNode->firstChild = NULL;
		nlNode->next = NULL;
		nlNode->iExtension = 1;
		if (ni->firstChild == NULL)
		{
			ni->firstChild = nlNode;
			lastChild = nlNode;
		}
		else
		{
			lastChild->next = nlNode;
			lastChild = nlNode;
		}
		return lastChild;
	}
	else
	{
		nbNoFreq++;
		bf_cursor = nlNode->NLStartinBf;
		delete nlNode;
	}
	return lastChild;
}

void traverse(NodeListTreeNode *curNode, NodeListTreeNode *curRoot, int level, int iExt)
{
    NodeListTreeNode *sibling = curRoot->firstChild;
	NodeListTreeNode *lastChild = NULL;
	while (sibling != NULL)
	{
        lastChild = isk_itemSeqExt(curNode, sibling, level, lastChild);
		lastChild = isk_itemExt(curNode, sibling, level, lastChild);
        sibling = sibling->next;
	}

	resultCount++;
	nlLenSum += curNode->NLLength;

	if (dump == 1)
	{
	    resultExt[resultLen] = iExt;
		result[resultLen++] = curNode->label;
		for (int i = 0; i < resultLen; i++)
        {
            if (i == 0 || resultExt[i] == 1)
            {
                fprintf(out, "%d ", item[result[i]].index);
            }
            else
            {
                fprintf(out, ", %d ", item[result[i]].index);
            }
        }
    	fprintf(out, "(%d %d)", curNode->support, curNode->NLLength);
		fprintf(out, "\n");
	}
	nlNodeCount++;

	int from_cursor = bf_cursor;
	int from_col = bf_col;
	int from_size = bf_currentSize;
	NodeListTreeNode *child = curNode->firstChild;
	NodeListTreeNode *next = NULL;
	while (child != NULL)
	{
		next = child->next;
        traverse(child, curNode, level + 1, child->iExtension);
        for (int c = bf_col; c > from_col; c--)
			delete[] bf[c];
		bf_col = from_col;
		bf_cursor = from_cursor;
		bf_currentSize = from_size;
		child = next;
	}
	if (dump == 1)
		resultLen--;
}

void deleteFPTree()
{
	ppcRoot.father = NULL;
	ppcRoot.rightSibling = NULL;
	PPCTreeNode *root = ppcRoot.firstChild;
	PPCTreeNode *next = NULL;
	while (root != NULL)
	{
		if (root->firstChild != NULL)
			root = root->firstChild;
		else
		{
			if (root->rightSibling != NULL)
			{
				next = root->rightSibling;
				delete root;
				root = next;
			}
			else
			{
				next = root->father;
				delete root;
				root = next;
				while (root != NULL)
				{
					if (root->rightSibling != NULL)
					{
						next = root->rightSibling;
						delete root;
						root = next;
						break;
					}
					next = root->father;
					delete root;
					root = next;
				}
			}
		}
	}
}

void deleteNLTree(NodeListTreeNode *root)
{
	NodeListTreeNode *cur = root->firstChild;
	NodeListTreeNode *next = NULL;
	while (cur != NULL)
	{
		next = cur->next;
		deleteNLTree(cur);
		cur = next;
	}
	delete root;
}

void showTree()
{
    NodeListTreeNode *curNode = nlRoot.firstChild;
	while (curNode != NULL)
	{
		int cursor_i = curNode->NLStartinBf;
        int col_i = curNode->NLCol;
        while (cursor_i < curNode->NLStartinBf + curNode->NLLength * 4)
        {
            printf("%d(<%d,%d>, level=%d, supp=%d)\n", item[curNode->label].index, bf[col_i][cursor_i], bf[col_i][cursor_i + 1], bf[col_i][cursor_i + 2], bf[col_i][cursor_i + 3]);
        	cursor_i += 4;
		}
        curNode = curNode->next;
	}
}

void run(Database& db, unordered_map<int, int> &itemNumMap)
{
	if (1 == dump)
	{
		out = fopen("sdp.txt", "wt");
		result = new int[numOfFItem];
		resultExt = new int[numOfFItem];
		resultLen = 0;
	}

	nlRoot.label = numOfFItem;
	nlRoot.firstChild = NULL;
	nlRoot.next = NULL;

	initializeTree();

	int from_cursor = bf_cursor;
	int from_col = bf_col;
	int from_size = bf_currentSize;

	NodeListTreeNode *curNode = nlRoot.firstChild;
	NodeListTreeNode *next = NULL;
	while (curNode != NULL)
	{
		next = curNode->next;
		traverse(curNode, &nlRoot, 1, 0);
		for (int c = bf_col; c > from_col; c--)
			delete[] bf[c];
		bf_col = from_col;
		bf_cursor = from_cursor;
		bf_currentSize = from_size;
		curNode = next;
	}

	printf("Nb.Nodes:%d, Nb.Patterns:%d, Avg:%.2f ", nlNodeCount, resultCount, nlLenSum / ((float)resultCount));
	if (1 == dump)
		fclose(out);
}

vector<Item> extractFrequentItems(const unordered_map<int, int>& supportMap, int minSup) {
    vector<Item> freqItems;
    int counter = 0;
    for (const auto& [item, count] : supportMap) {
        if (count >= minSup) {
            freqItems.push_back({item, counter++});
        }
    }
    return freqItems;
}

Sequence parseLine(const string& line) {
    Sequence sequence;
    Itemset currentItemset;
    istringstream iss(line);
    int value;

    while (iss >> value) {
        if (value == -1) {
            if (!currentItemset.empty()) {
                sequence.push_back(currentItemset);
                currentItemset.clear();
            }
        } else if (value == -2) {
            break;
        } else {
            currentItemset.push_back(value);
        }
    }
    return sequence;
}

unordered_map<int, int> countItemSupport(const Database& db) {
    unordered_map<int, int> supportMap;

    for (const auto& seq : db) {
        unordered_set<int> itemsInSequence;
        for (const auto& itemset : seq) {
            for (int item : itemset) {
                itemsInSequence.insert(item);
            }
        }
        for (int item : itemsInSequence) {
            supportMap[item]++;
        }
    }

    return supportMap;
}

void filterDatabase(Database& db, const unordered_map<int, int>& supportMap, int minSup) {
    for (auto& seq : db) {
        for (auto& itemset : seq) {
            itemset.erase(
                remove_if(itemset.begin(), itemset.end(), [&](int item) {
                    return supportMap.at(item) < minSup;
                }),
                itemset.end()
            );
        }

        seq.erase(
            remove_if(seq.begin(), seq.end(), [](const Itemset& is) {
                return is.empty();
            }),
            seq.end()
        );
    }

    db.erase(
        remove_if(db.begin(), db.end(), [](const Sequence& s) {
            return s.empty();
        }),
        db.end()
    );
}

unordered_map<int, int> buildItemNumMap(const vector<Item>& frequentItems) {
    unordered_map<int, int> itemToNum;
    for (const auto& fi : frequentItems) {
        itemToNum[fi.index] = fi.num;
    }
    return itemToNum;
}

int main(int argc, char **argv) {
    if (argc < 3)
	{
	  cout << "usage: SNASPM <DATAFILE> <MINSUP> [ISOUT]\n";
	  exit(1);
	}

	char *filename = argv[1];
	double THRESHOLD = atof(argv[2]);
	dump = (argc > 3) ? atoi(argv[3]) : 0;

	// Optimization 3: right-sized initial bf allocation
	bf_size = 1000000;
	bf_maxCols = 1024;
	bf = new int*[bf_maxCols];
	bf_currentSize = bf_size * 10;
	bf[0] = new int[bf_currentSize];

	bf_cursor = 0;
	bf_col = 0;
	clock_t start, end;

	start = clock();
	ifstream infile(filename);
    if (!infile.is_open()) {
        cerr << "Error: Cannot open file " << filename << endl;
        return 1;
    }

    Database db;
    string line;
    unordered_map<int, int> supportMap;
    while (getline(infile, line)) {
        if (line.empty()) continue;
        Sequence seq = parseLine(line);
        db.push_back(seq);
        unordered_set<int> itemsInSequence;
        for (const auto& itemset : seq) {
            for (int item : itemset) {
                itemsInSequence.insert(item);
            }
        }
        for (int item : itemsInSequence) {
            supportMap[item]++;
        }
    }
    infile.close();

    if (THRESHOLD < 1)
        Min_Support = round(THRESHOLD * db.size());
    else
        Min_Support = THRESHOLD;

    item = extractFrequentItems(supportMap, Min_Support);

    unordered_map<int, int> itemNumMap = buildItemNumMap(item);

    numOfFItem = item.size();

    buildTree(db, itemNumMap, supportMap);

    run(db, itemNumMap);
	end = clock();
	printf("Time: %.3f, Memory: ", (double)(end - start) / CLOCKS_PER_SEC);
	showMemoryInfo();
    return 0;
}
