/**
 * SNA-CSP: SN-list based Algorithm for Closed Sequential Pattern Mining
 *
 * Adapts the NAFCP approach (Le & Vo, ESWA 2015) from frequent closed itemset
 * mining to sequential pattern mining using SN-lists.
 *
 * Key idea: Use SN-list (fore-index, back-index, event, count) on a PPC-tree
 * with event information. During depth-first traversal, apply closure checking:
 *   - Backward Extension Check: If any single-item extension of pattern P has
 *     the same support as P, then P is not closed.
 *   - Subsumption Check: Hash closed patterns by support; before outputting,
 *     verify the pattern is not a sub-sequence of an already-found closed
 *     pattern with the same support.
 */

#include <stdio.h>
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

// ===================== Global Buffers =====================
int **bf;
int bf_cursor;
int bf_size;
int bf_col;
int bf_currentSize;

int numOfFItem;
int Min_Support;
int nbNodesPruned;

// Type definitions
using Itemset = vector<int>;
using Sequence = vector<Itemset>;
using Database = vector<Sequence>;

struct Item {
    int index;
    int num;
};

vector<Item> item;

// ===================== Tree Structures =====================
struct NodeListTreeNode {
    int label;
    NodeListTreeNode* firstChild;
    NodeListTreeNode* next;
    int iExtension;  // 0=sequence-extension, 1=item-extension
    int support;
    int NLStartinBf;
    int NLLength;
    int NLCol;
};

struct PPCTreeNode {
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

// ===================== Closed Pattern Storage =====================
// A closed sequential pattern: sequence of itemsets + support
struct ClosedPattern {
    vector<Itemset> pattern;  // the sequential pattern
    int support;
};

// Hash table: support -> list of closed patterns with that support
unordered_map<int, vector<ClosedPattern>> closedPatternsMap;
int closedCount = 0;

// ===================== Globals =====================
FILE *out;
int dump;
int pruning;
int *result;
int *resultExt;
int resultLen = 0;
int resultCount = 0;
long nlLenSum = 0;
int nbNoFreq = 0;

PPCTreeNode ppcRoot;
NodeListTreeNode nlRoot;
PPCTreeNode **headTable;
int *headTableLen;
int *itemsetCount;
int nlNodeCount = 0;



// ===================== Comparison for sorting =====================
int comp(const void *a, const void *b) {
    return (*(Item *)b).num - (*(Item *)a).num;
}

// ===================== Build PPC-Tree =====================
void buildTree(Database& db, unordered_map<int, int> itemNumMap,
               const unordered_map<int, int>& supportMap) {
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
            while (curPos != tLen) {
                PPCTreeNode *child = curRoot->firstChild;
                while (child != NULL) {
                    if (item[child->label].index == itemset[curPos] && child->event == event) {
                        curPos++;
                        child->count++;
                        curRoot = child;
                        break;
                    }
                    if (child->rightSibling == NULL) {
                        rightSibling = child;
                        child = NULL;
                        break;
                    }
                    child = child->rightSibling;
                }
                if (child == NULL) break;
            }
            for (int j = curPos; j < tLen; j++) {
                PPCTreeNode *ppcNode = new PPCTreeNode;
                ppcNode->label = itemNumMap[itemset[j]];
                if (rightSibling != NULL) {
                    rightSibling->rightSibling = ppcNode;
                    rightSibling = NULL;
                } else {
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
    while (root != NULL) {
        pre++;
        root->foreIndex = pre;

        if (headTable[root->label] == NULL) {
            headTable[root->label] = root;
            tempHead[root->label] = root;
        } else {
            tempHead[root->label]->labelSibling = root;
            tempHead[root->label] = root;
        }
        headTableLen[root->label]++;

        if (root->firstChild != NULL)
            root = root->firstChild;
        else {
            root->backIndex = last;
            last++;
            if (root->rightSibling != NULL)
                root = root->rightSibling;
            else {
                root = root->father;
                while (root != NULL) {
                    root->backIndex = last;
                    last++;
                    if (root->rightSibling != NULL) {
                        root = root->rightSibling;
                        break;
                    }
                    root = root->father;
                }
            }
        }
    }
    delete[] tempHead;
}



// ===================== Initialize SN-Lists for 1-items =====================
void initializeTree() {
    NodeListTreeNode *lastChild = NULL;
    for (int t = numOfFItem - 1; t >= 0; t--) {
        if (bf_cursor > bf_currentSize - headTableLen[t] * 4) {
            bf_col++;
            bf_cursor = 0;
            bf_currentSize = 10 * bf_size;
            bf[bf_col] = new int[bf_currentSize];
        }

        NodeListTreeNode *nlNode = new NodeListTreeNode;
        nlNode->label = t;
        nlNode->support = 0;
        nlNode->NLStartinBf = bf_cursor;
        nlNode->NLLength = 0;
        nlNode->NLCol = bf_col;
        nlNode->firstChild = NULL;
        nlNode->next = NULL;
        PPCTreeNode *ni = headTable[t];
        int prevFI = -1, prevBI = -1;
        while (ni != NULL) {
            if (prevFI > ni->foreIndex || prevBI < ni->backIndex) {
                nlNode->support += ni->count;
                prevFI = ni->foreIndex;
                prevBI = ni->backIndex;
            }
            bf[bf_col][bf_cursor++] = ni->foreIndex;
            bf[bf_col][bf_cursor++] = ni->backIndex;
            bf[bf_col][bf_cursor++] = ni->event;
            bf[bf_col][bf_cursor++] = ni->count;
            nlNode->NLLength++;
            ni = ni->labelSibling;
        }
        if (nlRoot.firstChild == NULL) {
            nlRoot.firstChild = nlNode;
            lastChild = nlNode;
        } else {
            lastChild->next = nlNode;
            lastChild = nlNode;
        }
    }
}

// ===================== SN-List Sequence Extension =====================
NodeListTreeNode *isk_itemSeqExt(NodeListTreeNode* ni, NodeListTreeNode* nj,
                                  int level, NodeListTreeNode *lastChild) {
    if ((bf_cursor + ni->NLLength * 4) > bf_currentSize) {
        bf_col++;
        bf_cursor = 0;
        bf_currentSize = bf_size > ni->NLLength * 1000 ? bf_size : ni->NLLength * 1000;
        bf[bf_col] = new int[bf_currentSize];
    }

    NodeListTreeNode *nlNode = new NodeListTreeNode;
    nlNode->support = 0;
    nlNode->NLStartinBf = bf_cursor;
    nlNode->NLCol = bf_col;
    nlNode->NLLength = 0;

    int fSupp = ni->support;

    int cursor_i = ni->NLStartinBf;
    int cursor_j = nj->NLStartinBf;
    int col_i = ni->NLCol;
    int col_j = nj->NLCol;
    int last_cur = -1;
    int prevFI = -1, prevBI = -1;

    while (cursor_i < (ni->NLStartinBf + ni->NLLength * 4) &&
           cursor_j < (nj->NLStartinBf + nj->NLLength * 4)) {
        if (bf[col_i][cursor_i] < bf[col_j][cursor_j] &&
            bf[col_i][cursor_i + 1] > bf[col_j][cursor_j + 1] &&
            bf[col_i][cursor_i + 2] < bf[col_j][cursor_j + 2]) {
            if (last_cur == cursor_j) {
                bf[bf_col][bf_cursor - 1] += bf[col_j][cursor_j + 3];
            } else {
                bf[bf_col][bf_cursor++] = bf[col_j][cursor_j];
                bf[bf_col][bf_cursor++] = bf[col_j][cursor_j + 1];
                bf[bf_col][bf_cursor++] = bf[col_j][cursor_j + 2];
                bf[bf_col][bf_cursor++] = bf[col_j][cursor_j + 3];
                nlNode->NLLength++;
            }
            if (prevFI > bf[col_j][cursor_j] || prevBI < bf[col_j][cursor_j + 1]) {
                nlNode->support += bf[col_j][cursor_j + 3];
                prevFI = bf[col_j][cursor_j];
                prevBI = bf[col_j][cursor_j + 1];
            }
            last_cur = cursor_j;
            cursor_j += 4;
        } else if (bf[col_i][cursor_i] > bf[col_j][cursor_j]) {
            cursor_j += 4;
        } else if (bf[col_i][cursor_i + 1] < bf[col_j][cursor_j + 1]) {
            if (pruning == 1)
                if (prevFI < bf[col_i][cursor_i] && prevBI < bf[col_i][cursor_i + 1] &&
                    bf[col_j][cursor_j] > bf[col_i][cursor_i] &&
                    bf[col_j][cursor_j + 1] > bf[col_i][cursor_i + 1]) {
                    fSupp -= bf[col_i][cursor_i + 3];
                    prevFI = bf[col_i][cursor_i];
                    prevBI = bf[col_i][cursor_i + 1];
                }
            cursor_i += 4;
        } else {
            cursor_j += 4;
        }
        if (pruning == 1)
            if (fSupp < Min_Support) {
                nbNodesPruned++;
                break;
            }
    }

    if (nlNode->support >= Min_Support) {
        nlNode->label = nj->label;
        nlNode->firstChild = NULL;
        nlNode->next = NULL;
        nlNode->iExtension = 0;
        if (ni->firstChild == NULL) {
            ni->firstChild = nlNode;
            lastChild = nlNode;
        } else {
            lastChild->next = nlNode;
            lastChild = nlNode;
        }
        return lastChild;
    } else {
        nbNoFreq++;
        bf_cursor = nlNode->NLStartinBf;
        delete nlNode;
    }
    return lastChild;
}



// ===================== SN-List Item Extension =====================
NodeListTreeNode *isk_itemExt(NodeListTreeNode* ni, NodeListTreeNode* nj,
                               int level, NodeListTreeNode *lastChild) {
    if (item[ni->label].num > item[nj->label].num)
        return lastChild;
    if (bf_cursor + ni->NLLength * 4 > bf_currentSize) {
        bf_col++;
        bf_cursor = 0;
        bf_currentSize = bf_size > ni->NLLength * 1000 ? bf_size : ni->NLLength * 1000;
        bf[bf_col] = new int[bf_currentSize];
    }

    NodeListTreeNode *nlNode = new NodeListTreeNode;
    nlNode->support = 0;
    nlNode->NLStartinBf = bf_cursor;
    nlNode->NLCol = bf_col;
    nlNode->NLLength = 0;

    int fSupp = ni->support;

    int cursor_i = ni->NLStartinBf;
    int cursor_j = nj->NLStartinBf;
    int col_i = ni->NLCol;
    int col_j = nj->NLCol;
    int last_cur = -1;
    int prevFI = -1, prevBI = -1;

    while (cursor_i < ni->NLStartinBf + ni->NLLength * 4 &&
           cursor_j < nj->NLStartinBf + nj->NLLength * 4) {
        if (bf[col_i][cursor_i] < bf[col_j][cursor_j] &&
            bf[col_i][cursor_i + 1] > bf[col_j][cursor_j + 1] &&
            bf[col_i][cursor_i + 2] == bf[col_j][cursor_j + 2]) {
            if (last_cur == cursor_j) {
                bf[bf_col][bf_cursor - 1] += bf[col_j][cursor_j + 3];
            } else {
                bf[bf_col][bf_cursor++] = bf[col_j][cursor_j];
                bf[bf_col][bf_cursor++] = bf[col_j][cursor_j + 1];
                bf[bf_col][bf_cursor++] = bf[col_j][cursor_j + 2];
                bf[bf_col][bf_cursor++] = bf[col_j][cursor_j + 3];
                nlNode->NLLength++;
            }
            if (prevFI > bf[col_j][cursor_j] || prevBI < bf[col_j][cursor_j + 1]) {
                nlNode->support += bf[col_j][cursor_j + 3];
                prevFI = bf[col_j][cursor_j];
                prevBI = bf[col_j][cursor_j + 1];
            }
            last_cur = cursor_j;
            cursor_j += 4;
        } else if (bf[col_i][cursor_i] > bf[col_j][cursor_j]) {
            cursor_j += 4;
        } else if (bf[col_i][cursor_i + 1] < bf[col_j][cursor_j + 1]) {
            if (pruning == 1)
                if (prevFI < bf[col_i][cursor_i] && prevBI < bf[col_i][cursor_i + 1] &&
                    bf[col_j][cursor_j] > bf[col_i][cursor_i] &&
                    bf[col_j][cursor_j + 1] > bf[col_i][cursor_i + 1]) {
                    fSupp -= bf[col_i][cursor_i + 3];
                    prevFI = bf[col_i][cursor_i];
                    prevBI = bf[col_i][cursor_i + 1];
                }
            cursor_i += 4;
        } else {
            cursor_i += 4;
        }
        if (pruning == 1)
            if (fSupp < Min_Support) {
                nbNodesPruned++;
                break;
            }
    }

    if (nlNode->support >= Min_Support) {
        nlNode->label = nj->label;
        nlNode->firstChild = NULL;
        nlNode->next = NULL;
        nlNode->iExtension = 1;
        if (ni->firstChild == NULL) {
            ni->firstChild = nlNode;
            lastChild = nlNode;
        } else {
            lastChild->next = nlNode;
            lastChild = nlNode;
        }
        return lastChild;
    } else {
        nbNoFreq++;
        bf_cursor = nlNode->NLStartinBf;
        delete nlNode;
    }
    return lastChild;
}



// ===================== Closure Checking =====================

/**
 * Convert the current result[] / resultExt[] path into a vector<Itemset>
 * representation for storage and comparison.
 */
vector<Itemset> buildPatternFromResult() {
    vector<Itemset> pattern;
    Itemset currentItemset;
    for (int i = 0; i < resultLen; i++) {
        if (i == 0 || resultExt[i] == 0) {
            // sequence-extension: start a new itemset
            if (!currentItemset.empty()) {
                pattern.push_back(currentItemset);
                currentItemset.clear();
            }
            currentItemset.push_back(item[result[i]].index);
        } else {
            // item-extension: add to current itemset
            currentItemset.push_back(item[result[i]].index);
        }
    }
    if (!currentItemset.empty()) {
        pattern.push_back(currentItemset);
    }
    return pattern;
}

/**
 * Check if pattern 'sub' is a sub-sequence of pattern 'sup'.
 * A sub-sequence means each itemset in 'sub' is a subset of some itemset in
 * 'sup', and the order is preserved.
 */
bool isSubset(const Itemset& a, const Itemset& b) {
    // Check if every element of a is in b
    for (int x : a) {
        if (find(b.begin(), b.end(), x) == b.end())
            return false;
    }
    return true;
}

bool isSubSequence(const vector<Itemset>& sub, const vector<Itemset>& sup) {
    if (sub.size() > sup.size()) return false;
    int j = 0;
    for (int i = 0; i < (int)sup.size() && j < (int)sub.size(); i++) {
        if (isSubset(sub[j], sup[i])) {
            j++;
        }
    }
    return j == (int)sub.size();
}

/**
 * Backward closure check (adapted from NAFCP Theorem 2):
 * If any single child of node curNode has the same support as curNode,
 * then curNode is NOT closed (it can be extended without losing support).
 */
bool hasBackwardExtension(NodeListTreeNode *curNode) {
    NodeListTreeNode *child = curNode->firstChild;
    while (child != NULL) {
        if (child->support == curNode->support)
            return true;
        child = child->next;
    }
    return false;
}

/**
 * Subsumption check (adapted from NAFCP):
 * Check if the current pattern is a sub-sequence of any already-discovered
 * closed pattern with the same support.
 */
bool isSubsumed(const vector<Itemset>& pattern, int support) {
    auto it = closedPatternsMap.find(support);
    if (it == closedPatternsMap.end()) return false;
    for (const auto& cp : it->second) {
        if (isSubSequence(pattern, cp.pattern)) {
            return true;
        }
    }
    return false;
}

/**
 * Store a closed pattern.
 */
void storeClosedPattern(const vector<Itemset>& pattern, int support) {
    ClosedPattern cp;
    cp.pattern = pattern;
    cp.support = support;
    closedPatternsMap[support].push_back(cp);
    closedCount++;
}

/**
 * Output a closed pattern to file.
 */
void outputClosedPattern(const vector<Itemset>& pattern, int support) {
    if (dump == 1 && out != NULL) {
        for (int i = 0; i < (int)pattern.size(); i++) {
            if (i > 0) fprintf(out, ", ");
            for (int j = 0; j < (int)pattern[i].size(); j++) {
                if (j > 0) fprintf(out, " ");
                fprintf(out, "%d", pattern[i][j]);
            }
        }
        fprintf(out, " (%d)\n", support);
    }
}



// ===================== Depth-First Traversal with Closure Check =====================
void traverse(NodeListTreeNode *curNode, NodeListTreeNode *curRoot,
              int level, int iExt) {
    // Step 1: Generate all children (extensions)
    NodeListTreeNode *sibling = curRoot->firstChild;
    NodeListTreeNode *lastChild = NULL;
    while (sibling != NULL) {
        lastChild = isk_itemSeqExt(curNode, sibling, level, lastChild);
        lastChild = isk_itemExt(curNode, sibling, level, lastChild);
        sibling = sibling->next;
    }

    resultCount++;
    nlLenSum += curNode->NLLength;

    // Step 2: Build current pattern representation
    resultExt[resultLen] = iExt;
    result[resultLen++] = curNode->label;

    // Step 3: Closure check
    // Backward extension check: if any child has same support, this node is not closed
    bool isClosed = !hasBackwardExtension(curNode);

    if (isClosed) {
        // Build the pattern and do subsumption check
        vector<Itemset> pattern = buildPatternFromResult();
        if (!isSubsumed(pattern, curNode->support)) {
            // This is a closed sequential pattern!
            storeClosedPattern(pattern, curNode->support);
            outputClosedPattern(pattern, curNode->support);
        }
    }

    nlNodeCount++;

    // Step 4: Recurse into children
    int from_cursor = bf_cursor;
    int from_col = bf_col;
    int from_size = bf_currentSize;
    NodeListTreeNode *child = curNode->firstChild;
    NodeListTreeNode *next = NULL;
    while (child != NULL) {
        next = child->next;
        traverse(child, curNode, level + 1, child->iExtension);
        for (int c = bf_col; c > from_col; c--)
            delete[] bf[c];
        bf_col = from_col;
        bf_cursor = from_cursor;
        bf_currentSize = from_size;
        child = next;
    }

    resultLen--;
}

// ===================== Main Run =====================
void run(Database& db, unordered_map<int, int>& itemNumMap) {
    result = new int[numOfFItem];
    resultExt = new int[numOfFItem];
    resultLen = 0;

    if (1 == dump) {
        out = fopen("csp_output.txt", "wt");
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
    while (curNode != NULL) {
        next = curNode->next;
        traverse(curNode, &nlRoot, 1, 0);
        for (int c = bf_col; c > from_col; c--)
            delete[] bf[c];
        bf_col = from_col;
        bf_cursor = from_cursor;
        bf_currentSize = from_size;
        curNode = next;
    }

    printf("Nb.Nodes:%d, Nb.ClosedPatterns:%d, Nb.AllFreqPatterns:%d, Nb.Nodes.Pruned:%d, Avg.NLLen:%.2f\n",
           nlNodeCount, closedCount, resultCount, nbNodesPruned,
           nlLenSum / ((float)resultCount));

    if (1 == dump)
        fclose(out);
}



// ===================== Utility Functions =====================

vector<Item> extractFrequentItems(const unordered_map<int, int>& supportMap, int minSup) {
    vector<Item> freqItems;
    int counter = 0;
    for (const auto& [itm, count] : supportMap) {
        if (count >= minSup) {
            freqItems.push_back({itm, counter++});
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
            for (int itm : itemset) {
                itemsInSequence.insert(itm);
            }
        }
        for (int itm : itemsInSequence) {
            supportMap[itm]++;
        }
    }
    return supportMap;
}

unordered_map<int, int> buildItemNumMap(const vector<Item>& frequentItems) {
    unordered_map<int, int> itemToNum;
    for (const auto& fi : frequentItems) {
        itemToNum[fi.index] = fi.num;
    }
    return itemToNum;
}

// ===================== Delete Trees =====================
void deleteFPTree() {
    ppcRoot.father = NULL;
    ppcRoot.rightSibling = NULL;
    PPCTreeNode *root = ppcRoot.firstChild;
    PPCTreeNode *next = NULL;
    while (root != NULL) {
        if (root->firstChild != NULL)
            root = root->firstChild;
        else {
            if (root->rightSibling != NULL) {
                next = root->rightSibling;
                delete root;
                root = next;
            } else {
                next = root->father;
                delete root;
                root = next;
                while (root != NULL) {
                    if (root->rightSibling != NULL) {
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

// ===================== Main =====================
int main(int argc, char **argv) {
    if (argc < 4) {
        cout << "Usage: SNA-CSP <DATAFILE> <MINSUP> <OUTPUT(0/1)> <PRUNING(0/1)>\n";
        cout << "  DATAFILE: path to sequence database (SPMF format)\n";
        cout << "  MINSUP:   minimum support (fraction <1 or absolute >=1)\n";
        cout << "  OUTPUT:   1 = write closed patterns to csp_output.txt, 0 = count only\n";
        cout << "  PRUNING:  1 = enable SN-list pruning, 0 = disable\n";
        exit(1);
    }

    char *filename = argv[1];
    double THRESHOLD = atof(argv[2]);
    dump = atoi(argv[3]);
    pruning = atoi(argv[4]);

    bf_size = 1000000;
    bf = new int*[100000];
    bf_currentSize = bf_size * 10;
    bf[0] = new int[bf_currentSize];

    nbNodesPruned = 0;
    bf_cursor = 0;
    bf_col = 0;
    clock_t start, end;

    // Read Dataset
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
            for (int itm : itemset) {
                itemsInSequence.insert(itm);
            }
        }
        for (int itm : itemsInSequence) {
            supportMap[itm]++;
        }
    }
    infile.close();

    if (THRESHOLD < 1)
        Min_Support = round(THRESHOLD * db.size());
    else
        Min_Support = (int)THRESHOLD;

    // Get list of frequent items
    item = extractFrequentItems(supportMap, Min_Support);

    // Build map from item -> num
    unordered_map<int, int> itemNumMap = buildItemNumMap(item);

    numOfFItem = item.size();

    printf("Database: %d sequences, %d frequent items, MinSup=%d\n",
           (int)db.size(), numOfFItem, Min_Support);

    buildTree(db, itemNumMap, supportMap);

    run(db, itemNumMap);

    end = clock();
    printf("Time: %.3f seconds\n", (double)(end - start) / CLOCKS_PER_SEC);

    return 0;
}
// Example usage:
// ./sna_csp sdb.txt 0.5 1 1
