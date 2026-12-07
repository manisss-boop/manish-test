/*
 * Library Management System (extended version)
 *
 * Features
 *   Books   : add, list, search, edit, delete, sort
 *   Members : register, list, search, delete, view a member's loans
 *   Loans   : borrow (limit 3 per member), return (with late fine),
 *             renew (once), overdue list, current loan list
 *   Reports : statistics, most popular books, books per category
 *   Data    : save/load to a binary file, sample data, reset
 *   Other   : simulated calendar ("day" counter) so due dates and fines work
 *
 * C concepts used: variables, operators, printf/fgets, if/else, switch,
 * for/while/do-while, arrays, strings, structures, user-defined functions,
 * and file input/output (fopen, fread, fwrite).
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>

/* ------------------------------------------------------------------ */
/* Constants                                                            */
/* ------------------------------------------------------------------ */
#define MAX_BOOKS        200
#define MAX_MEMBERS      100
#define MAX_LOAN_RECORDS 1000
#define TITLE_LEN        100
#define AUTHOR_LEN       50
#define CATEGORY_LEN     30
#define NAME_LEN         40
#define PHONE_LEN        20
#define MAX_LOANS        3      /* books one member may hold at once   */
#define LOAN_DAYS        14     /* default loan period                 */
#define RENEW_DAYS       7      /* extra days given by one renewal     */
#define MAX_RENEWALS     1
#define FINE_PER_DAY     100    /* currency units per late day         */
#define DATA_FILE        "library.dat"
#define FILE_MAGIC       0x4C494231  /* "LIB1" */

/* ------------------------------------------------------------------ */
/* Data structures                                                      */
/* ------------------------------------------------------------------ */
typedef struct {
    int  id;
    char title[TITLE_LEN];
    char author[AUTHOR_LEN];
    char category[CATEGORY_LEN];
    int  copies;        /* total copies owned          */
    int  available;     /* copies currently on shelf   */
    int  timesBorrowed; /* for popularity report       */
} Book;

typedef struct {
    int  id;
    char name[NAME_LEN];
    char phone[PHONE_LEN];
} Member;

typedef struct {
    int bookId;
    int memberId;
    int borrowDay;
    int dueDay;
    int returnDay;      /* -1 while still on loan */
    int renewals;
    int fine;           /* fine charged on return */
} Loan;

/* ------------------------------------------------------------------ */
/* Global state                                                         */
/* ------------------------------------------------------------------ */
static Book   books[MAX_BOOKS];
static Member members[MAX_MEMBERS];
static Loan   loans[MAX_LOAN_RECORDS];
static int bookCount = 0, memberCount = 0, loanCount = 0;
static int nextBookId = 1, nextMemberId = 1;
static int today = 1;           /* simulated calendar day */
static int unsavedChanges = 0;

/* ------------------------------------------------------------------ */
/* Input helpers                                                        */
/* ------------------------------------------------------------------ */
static int readLine(const char *prompt, char *buf, int size)
{
    printf("%s", prompt);
    if (fgets(buf, size, stdin) == NULL) {
        buf[0] = '\0';
        return 0;
    }
    buf[strcspn(buf, "\n")] = '\0';
    return 1;
}

static int readInt(const char *prompt, int min, int max)
{
    char tmp[64];
    char *end;
    long v;
    while (1) {
        if (!readLine(prompt, tmp, sizeof tmp)) exit(0);   /* EOF */
        v = strtol(tmp, &end, 10);
        if (end != tmp && *end == '\0' && v >= min && v <= max)
            return (int)v;
        printf("  Please enter a number between %d and %d.\n", min, max);
    }
}

static int readNonEmpty(const char *prompt, char *buf, int size)
{
    while (1) {
        if (!readLine(prompt, buf, size)) exit(0);
        if (buf[0] != '\0') return 1;
        printf("  This field cannot be empty.\n");
    }
}

static int confirm(const char *question)
{
    char tmp[16];
    printf("%s (y/n): ", question);
    if (!fgets(tmp, sizeof tmp, stdin)) return 0;
    return tolower((unsigned char)tmp[0]) == 'y';
}

static void pause_screen(void)
{
    char tmp[8];
    printf("\nPress Enter to continue...");
    fgets(tmp, sizeof tmp, stdin);
}

/* Case-insensitive substring test */
static int containsIgnoreCase(const char *hay, const char *needle)
{
    size_t n = strlen(needle), h = strlen(hay), i, j;
    if (n == 0) return 1;
    for (i = 0; i + n <= h; i++) {
        for (j = 0; j < n; j++)
            if (tolower((unsigned char)hay[i + j]) !=
                tolower((unsigned char)needle[j])) break;
        if (j == n) return 1;
    }
    return 0;
}

/* ------------------------------------------------------------------ */
/* Lookup helpers                                                       */
/* ------------------------------------------------------------------ */
static int findBookIndex(int id)
{
    int i;
    for (i = 0; i < bookCount; i++)
        if (books[i].id == id) return i;
    return -1;
}

static int findMemberIndex(int id)
{
    int i;
    for (i = 0; i < memberCount; i++)
        if (members[i].id == id) return i;
    return -1;
}

static int activeLoansOfMember(int memberId)
{
    int i, c = 0;
    for (i = 0; i < loanCount; i++)
        if (loans[i].memberId == memberId && loans[i].returnDay < 0) c++;
    return c;
}

static int activeLoansOfBook(int bookId)
{
    int i, c = 0;
    for (i = 0; i < loanCount; i++)
        if (loans[i].bookId == bookId && loans[i].returnDay < 0) c++;
    return c;
}

/* Index of the open loan for this book + member, or -1 */
static int findOpenLoan(int bookId, int memberId)
{
    int i;
    for (i = 0; i < loanCount; i++)
        if (loans[i].bookId == bookId && loans[i].memberId == memberId &&
            loans[i].returnDay < 0) return i;
    return -1;
}

/* ------------------------------------------------------------------ */
/* Printing helpers                                                     */
/* ------------------------------------------------------------------ */
static void printBookHeader(void)
{
    printf("\n%-4s %-30s %-20s %-14s %5s %5s\n",
           "ID", "Title", "Author", "Category", "Avail", "Total");
    printf("---- ------------------------------ -------------------- "
           "-------------- ----- -----\n");
}

static void printBookRow(const Book *b)
{
    printf("%-4d %-30.30s %-20.20s %-14.14s %5d %5d\n",
           b->id, b->title, b->author, b->category, b->available, b->copies);
}

static void printMemberHeader(void)
{
    printf("\n%-4s %-30s %-15s %5s\n", "ID", "Name", "Phone", "Loans");
    printf("---- ------------------------------ --------------- -----\n");
}

static void printMemberRow(const Member *m)
{
    printf("%-4d %-30.30s %-15.15s %5d\n",
           m->id, m->name, m->phone, activeLoansOfMember(m->id));
}

static void printLoanHeader(void)
{
    printf("\n%-4s %-26s %-18s %6s %6s %5s\n",
           "Book", "Title", "Member", "Out", "Due", "Late");
    printf("---- -------------------------- ------------------ "
           "------ ------ -----\n");
}

static void printLoanRow(const Loan *l)
{
    int bi = findBookIndex(l->bookId);
    int mi = findMemberIndex(l->memberId);
    int late = today - l->dueDay;
    printf("%-4d %-26.26s %-18.18s %6d %6d %5d\n",
           l->bookId,
           bi >= 0 ? books[bi].title : "(deleted)",
           mi >= 0 ? members[mi].name : "(deleted)",
           l->borrowDay, l->dueDay, late > 0 ? late : 0);
}

/* ------------------------------------------------------------------ */
/* Books                                                                */
/* ------------------------------------------------------------------ */
static void addBook(void)
{
    Book b;
    if (bookCount >= MAX_BOOKS) {
        printf("The book list is full.\n");
        return;
    }
    memset(&b, 0, sizeof b);
    b.id = nextBookId;
    readNonEmpty("Title    : ", b.title, TITLE_LEN);
    readNonEmpty("Author   : ", b.author, AUTHOR_LEN);
    readNonEmpty("Category : ", b.category, CATEGORY_LEN);
    b.copies = readInt("Copies   : ", 1, 99);
    b.available = b.copies;
    books[bookCount++] = b;
    nextBookId++;
    unsavedChanges = 1;
    printf("Book added with ID %d.\n", b.id);
}

static void listBooks(void)
{
    int i;
    if (bookCount == 0) { printf("No books yet.\n"); return; }
    printBookHeader();
    for (i = 0; i < bookCount; i++) printBookRow(&books[i]);
    printf("\n%d title(s).\n", bookCount);
}

static void searchBooks(void)
{
    char key[TITLE_LEN];
    int i, found = 0;
    readNonEmpty("Search (title / author / category): ", key, sizeof key);
    for (i = 0; i < bookCount; i++) {
        if (containsIgnoreCase(books[i].title, key) ||
            containsIgnoreCase(books[i].author, key) ||
            containsIgnoreCase(books[i].category, key)) {
            if (!found) printBookHeader();
            printBookRow(&books[i]);
            found++;
        }
    }
    if (!found) printf("No matching books.\n");
    else printf("\n%d match(es).\n", found);
}

static void editBook(void)
{
    int id = readInt("Book ID to edit: ", 1, 999999);
    int idx = findBookIndex(id);
    int choice, onLoan, newCopies;
    char tmp[TITLE_LEN];

    if (idx < 0) { printf("Book not found.\n"); return; }
    printBookHeader();
    printBookRow(&books[idx]);

    printf("\n1. Title\n2. Author\n3. Category\n4. Number of copies\n0. Cancel\n");
    choice = readInt("Edit which field? ", 0, 4);
    switch (choice) {
    case 1:
        readNonEmpty("New title: ", tmp, TITLE_LEN);
        strcpy(books[idx].title, tmp);
        break;
    case 2:
        readNonEmpty("New author: ", tmp, AUTHOR_LEN);
        strcpy(books[idx].author, tmp);
        break;
    case 3:
        readNonEmpty("New category: ", tmp, CATEGORY_LEN);
        strcpy(books[idx].category, tmp);
        break;
    case 4:
        onLoan = books[idx].copies - books[idx].available;
        newCopies = readInt("New total copies: ", 1, 99);
        if (newCopies < onLoan) {
            printf("Cannot go below %d: that many are on loan.\n", onLoan);
            return;
        }
        books[idx].copies = newCopies;
        books[idx].available = newCopies - onLoan;
        break;
    default:
        return;
    }
    unsavedChanges = 1;
    printf("Book updated.\n");
}

static void deleteBook(void)
{
    int id = readInt("Book ID to delete: ", 1, 999999);
    int idx = findBookIndex(id), i;

    if (idx < 0) { printf("Book not found.\n"); return; }
    if (activeLoansOfBook(id) > 0) {
        printf("Cannot delete: copies of this book are on loan.\n");
        return;
    }
    printBookHeader();
    printBookRow(&books[idx]);
    if (!confirm("Delete this book?")) return;
    for (i = idx; i < bookCount - 1; i++) books[i] = books[i + 1];
    bookCount--;
    unsavedChanges = 1;
    printf("Book deleted.\n");
}

static int cmpTitle(const void *a, const void *b)
{
    const Book *x = a, *y = b;
    const char *p = x->title, *q = y->title;
    while (*p && *q && tolower((unsigned char)*p) == tolower((unsigned char)*q)) {
        p++; q++;
    }
    return tolower((unsigned char)*p) - tolower((unsigned char)*q);
}

static int cmpAuthor(const void *a, const void *b)
{
    const Book *x = a, *y = b;
    const char *p = x->author, *q = y->author;
    while (*p && *q && tolower((unsigned char)*p) == tolower((unsigned char)*q)) {
        p++; q++;
    }
    return tolower((unsigned char)*p) - tolower((unsigned char)*q);
}

static int cmpId(const void *a, const void *b)
{
    return ((const Book *)a)->id - ((const Book *)b)->id;
}

static int cmpPopular(const void *a, const void *b)
{
    return ((const Book *)b)->timesBorrowed - ((const Book *)a)->timesBorrowed;
}

static void sortBooks(void)
{
    int choice;
    printf("\n1. By title\n2. By author\n3. By ID\n4. By popularity\n0. Cancel\n");
    choice = readInt("Sort by: ", 0, 4);
    if (choice == 0 || bookCount < 2) return;
    switch (choice) {
    case 1: qsort(books, bookCount, sizeof(Book), cmpTitle);   break;
    case 2: qsort(books, bookCount, sizeof(Book), cmpAuthor);  break;
    case 3: qsort(books, bookCount, sizeof(Book), cmpId);      break;
    case 4: qsort(books, bookCount, sizeof(Book), cmpPopular); break;
    }
    unsavedChanges = 1;
    listBooks();
}

static void bookMenu(void)
{
    int choice;
    do {
        printf("\n=== BOOKS ===\n"
               "1. Add book\n2. List books\n3. Search books\n"
               "4. Edit book\n5. Delete book\n6. Sort books\n0. Back\n");
        choice = readInt("Choice: ", 0, 6);
        switch (choice) {
        case 1: addBook();     break;
        case 2: listBooks();   break;
        case 3: searchBooks(); break;
        case 4: editBook();    break;
        case 5: deleteBook();  break;
        case 6: sortBooks();   break;
        }
        if (choice != 0) pause_screen();
    } while (choice != 0);
}

/* ------------------------------------------------------------------ */
/* Members                                                              */
/* ------------------------------------------------------------------ */
static void registerMember(void)
{
    Member m;
    if (memberCount >= MAX_MEMBERS) {
        printf("The member list is full.\n");
        return;
    }
    memset(&m, 0, sizeof m);
    m.id = nextMemberId;
    readNonEmpty("Name  : ", m.name, NAME_LEN);
    readNonEmpty("Phone : ", m.phone, PHONE_LEN);
    members[memberCount++] = m;
    nextMemberId++;
    unsavedChanges = 1;
    printf("Member registered with ID %d.\n", m.id);
}

static void listMembers(void)
{
    int i;
    if (memberCount == 0) { printf("No members yet.\n"); return; }
    printMemberHeader();
    for (i = 0; i < memberCount; i++) printMemberRow(&members[i]);
    printf("\n%d member(s).\n", memberCount);
}

static void searchMembers(void)
{
    char key[NAME_LEN];
    int i, found = 0;
    readNonEmpty("Search (name / phone): ", key, sizeof key);
    for (i = 0; i < memberCount; i++) {
        if (containsIgnoreCase(members[i].name, key) ||
            containsIgnoreCase(members[i].phone, key)) {
            if (!found) printMemberHeader();
            printMemberRow(&members[i]);
            found++;
        }
    }
    if (!found) printf("No matching members.\n");
}

static void deleteMember(void)
{
    int id = readInt("Member ID to delete: ", 1, 999999);
    int idx = findMemberIndex(id), i;

    if (idx < 0) { printf("Member not found.\n"); return; }
    if (activeLoansOfMember(id) > 0) {
        printf("Cannot delete: this member still has books on loan.\n");
        return;
    }
    printMemberHeader();
    printMemberRow(&members[idx]);
    if (!confirm("Delete this member?")) return;
    for (i = idx; i < memberCount - 1; i++) members[i] = members[i + 1];
    memberCount--;
    unsavedChanges = 1;
    printf("Member deleted.\n");
}

static void viewMemberLoans(void)
{
    int id = readInt("Member ID: ", 1, 999999);
    int idx = findMemberIndex(id), i, found = 0;

    if (idx < 0) { printf("Member not found.\n"); return; }
    printf("\nLoans for %s:\n", members[idx].name);
    for (i = 0; i < loanCount; i++) {
        if (loans[i].memberId == id && loans[i].returnDay < 0) {
            if (!found) printLoanHeader();
            printLoanRow(&loans[i]);
            found++;
        }
    }
    if (!found) printf("No books currently on loan.\n");
}

static void memberMenu(void)
{
    int choice;
    do {
        printf("\n=== MEMBERS ===\n"
               "1. Register member\n2. List members\n3. Search members\n"
               "4. Delete member\n5. View member's loans\n0. Back\n");
        choice = readInt("Choice: ", 0, 5);
        switch (choice) {
        case 1: registerMember(); break;
        case 2: listMembers();    break;
        case 3: searchMembers();  break;
        case 4: deleteMember();   break;
        case 5: viewMemberLoans();break;
        }
        if (choice != 0) pause_screen();
    } while (choice != 0);
}

/* ------------------------------------------------------------------ */
/* Loans                                                                */
/* ------------------------------------------------------------------ */
static void borrowBook(void)
{
    int mid = readInt("Member ID: ", 1, 999999);
    int bid, mi, bi;
    Loan l;

    mi = findMemberIndex(mid);
    if (mi < 0) { printf("Member not found.\n"); return; }
    if (activeLoansOfMember(mid) >= MAX_LOANS) {
        printf("%s already has %d books (limit reached).\n",
               members[mi].name, MAX_LOANS);
        return;
    }
    bid = readInt("Book ID  : ", 1, 999999);
    bi = findBookIndex(bid);
    if (bi < 0) { printf("Book not found.\n"); return; }
    if (books[bi].available <= 0) {
        printf("No copies of \"%s\" are available.\n", books[bi].title);
        return;
    }
    if (findOpenLoan(bid, mid) >= 0) {
        printf("This member already has a copy of that book.\n");
        return;
    }
    if (loanCount >= MAX_LOAN_RECORDS) {
        printf("Loan history is full; reset or archive data first.\n");
        return;
    }
    l.bookId = bid;
    l.memberId = mid;
    l.borrowDay = today;
    l.dueDay = today + LOAN_DAYS;
    l.returnDay = -1;
    l.renewals = 0;
    l.fine = 0;
    loans[loanCount++] = l;
    books[bi].available--;
    books[bi].timesBorrowed++;
    unsavedChanges = 1;
    printf("\"%s\" lent to %s. Due on day %d.\n",
           books[bi].title, members[mi].name, l.dueDay);
}

static void returnBook(void)
{
    int mid = readInt("Member ID: ", 1, 999999);
    int bid = readInt("Book ID  : ", 1, 999999);
    int li = findOpenLoan(bid, mid);
    int bi, late;

    if (li < 0) { printf("No such open loan.\n"); return; }
    bi = findBookIndex(bid);
    loans[li].returnDay = today;
    late = today - loans[li].dueDay;
    loans[li].fine = late > 0 ? late * FINE_PER_DAY : 0;
    if (bi >= 0) books[bi].available++;
    unsavedChanges = 1;
    printf("Book returned on day %d.\n", today);
    if (loans[li].fine > 0)
        printf("LATE by %d day(s). Fine due: %d\n", late, loans[li].fine);
    else
        printf("Returned on time. No fine.\n");
}

static void renewBook(void)
{
    int mid = readInt("Member ID: ", 1, 999999);
    int bid = readInt("Book ID  : ", 1, 999999);
    int li = findOpenLoan(bid, mid);

    if (li < 0) { printf("No such open loan.\n"); return; }
    if (loans[li].renewals >= MAX_RENEWALS) {
        printf("This loan was already renewed the maximum number of times.\n");
        return;
    }
    if (today > loans[li].dueDay) {
        printf("This loan is overdue; return it instead of renewing.\n");
        return;
    }
    loans[li].dueDay += RENEW_DAYS;
    loans[li].renewals++;
    unsavedChanges = 1;
    printf("Renewed. New due day: %d.\n", loans[li].dueDay);
}

static void listOverdue(void)
{
    int i, found = 0, total = 0;
    for (i = 0; i < loanCount; i++) {
        if (loans[i].returnDay < 0 && today > loans[i].dueDay) {
            if (!found) printLoanHeader();
            printLoanRow(&loans[i]);
            total += (today - loans[i].dueDay) * FINE_PER_DAY;
            found++;
        }
    }
    if (!found) printf("No overdue loans.\n");
    else printf("\n%d overdue loan(s). Fines accrued so far: %d\n", found, total);
}

static void listCurrentLoans(void)
{
    int i, found = 0;
    for (i = 0; i < loanCount; i++) {
        if (loans[i].returnDay < 0) {
            if (!found) printLoanHeader();
            printLoanRow(&loans[i]);
            found++;
        }
    }
    if (!found) printf("No books are currently on loan.\n");
    else printf("\n%d book(s) on loan.\n", found);
}

static void advanceCalendar(void)
{
    int d = readInt("Advance how many days (1-365)? ", 1, 365);
    today += d;
    unsavedChanges = 1;
    printf("It is now day %d.\n", today);
}

static void loanMenu(void)
{
    int choice;
    do {
        printf("\n=== LOANS === (today = day %d)\n"
               "1. Borrow book\n2. Return book\n3. Renew loan\n"
               "4. Current loans\n5. Overdue loans\n6. Advance calendar\n0. Back\n",
               today);
        choice = readInt("Choice: ", 0, 6);
        switch (choice) {
        case 1: borrowBook();       break;
        case 2: returnBook();       break;
        case 3: renewBook();        break;
        case 4: listCurrentLoans(); break;
        case 5: listOverdue();      break;
        case 6: advanceCalendar();  break;
        }
        if (choice != 0) pause_screen();
    } while (choice != 0);
}

/* ------------------------------------------------------------------ */
/* Reports                                                              */
/* ------------------------------------------------------------------ */
static void showStatistics(void)
{
    int i, totalCopies = 0, available = 0, onLoan = 0, overdue = 0;
    int returned = 0, fines = 0;

    for (i = 0; i < bookCount; i++) {
        totalCopies += books[i].copies;
        available   += books[i].available;
    }
    for (i = 0; i < loanCount; i++) {
        if (loans[i].returnDay < 0) {
            onLoan++;
            if (today > loans[i].dueDay) overdue++;
        } else {
            returned++;
            fines += loans[i].fine;
        }
    }
    printf("\n--- Library statistics (day %d) ---\n", today);
    printf("Titles            : %d\n", bookCount);
    printf("Total copies      : %d\n", totalCopies);
    printf("Copies on shelf   : %d\n", available);
    printf("Members           : %d\n", memberCount);
    printf("Loans in progress : %d (overdue: %d)\n", onLoan, overdue);
    printf("Loans completed   : %d\n", returned);
    printf("Fines collected   : %d\n", fines);
}

static void popularBooks(void)
{
    Book copy[MAX_BOOKS];
    int i, n;

    if (bookCount == 0) { printf("No books yet.\n"); return; }
    memcpy(copy, books, sizeof(Book) * bookCount);
    qsort(copy, bookCount, sizeof(Book), cmpPopular);
    n = bookCount < 5 ? bookCount : 5;
    printf("\n--- Most popular books ---\n");
    for (i = 0; i < n; i++)
        printf("%d. %-30.30s by %-20.20s  (%d loans)\n",
               i + 1, copy[i].title, copy[i].author, copy[i].timesBorrowed);
}

static void booksPerCategory(void)
{
    int i, j, seen;
    if (bookCount == 0) { printf("No books yet.\n"); return; }
    printf("\n--- Titles per category ---\n");
    for (i = 0; i < bookCount; i++) {
        int count = 0;
        seen = 0;
        for (j = 0; j < i; j++)
            if (containsIgnoreCase(books[j].category, books[i].category) &&
                strlen(books[j].category) == strlen(books[i].category)) {
                seen = 1;
                break;
            }
        if (seen) continue;
        for (j = 0; j < bookCount; j++)
            if (strlen(books[j].category) == strlen(books[i].category) &&
                containsIgnoreCase(books[j].category, books[i].category))
                count++;
        printf("%-20s : %d\n", books[i].category, count);
    }
}

static void reportMenu(void)
{
    int choice;
    do {
        printf("\n=== REPORTS ===\n"
               "1. Statistics\n2. Most popular books\n"
               "3. Books per category\n0. Back\n");
        choice = readInt("Choice: ", 0, 3);
        switch (choice) {
        case 1: showStatistics();   break;
        case 2: popularBooks();     break;
        case 3: booksPerCategory(); break;
        }
        if (choice != 0) pause_screen();
    } while (choice != 0);
}

/* ------------------------------------------------------------------ */
/* File I/O                                                             */
/* ------------------------------------------------------------------ */
static int saveData(void)
{
    FILE *fp = fopen(DATA_FILE, "wb");
    int magic = FILE_MAGIC;
    if (!fp) { printf("Could not open %s for writing.\n", DATA_FILE); return 0; }

    fwrite(&magic,       sizeof(int), 1, fp);
    fwrite(&today,       sizeof(int), 1, fp);
    fwrite(&nextBookId,  sizeof(int), 1, fp);
    fwrite(&nextMemberId,sizeof(int), 1, fp);
    fwrite(&bookCount,   sizeof(int), 1, fp);
    fwrite(&memberCount, sizeof(int), 1, fp);
    fwrite(&loanCount,   sizeof(int), 1, fp);
    fwrite(books,   sizeof(Book),   bookCount,   fp);
    fwrite(members, sizeof(Member), memberCount, fp);
    fwrite(loans,   sizeof(Loan),   loanCount,   fp);

    if (ferror(fp)) {
        fclose(fp);
        printf("Error while writing %s.\n", DATA_FILE);
        return 0;
    }
    fclose(fp);
    unsavedChanges = 0;
    printf("Data saved to %s.\n", DATA_FILE);
    return 1;
}

static int loadData(int quiet)
{
    FILE *fp = fopen(DATA_FILE, "rb");
    int magic = 0, t, nb, nm, ni, nbid, nmid;

    if (!fp) {
        if (!quiet) printf("No saved data file found.\n");
        return 0;
    }
    if (fread(&magic, sizeof(int), 1, fp) != 1 || magic != FILE_MAGIC) {
        fclose(fp);
        printf("%s is not a valid library file.\n", DATA_FILE);
        return 0;
    }
    if (fread(&t,    sizeof(int), 1, fp) != 1 ||
        fread(&nbid, sizeof(int), 1, fp) != 1 ||
        fread(&nmid, sizeof(int), 1, fp) != 1 ||
        fread(&nb,   sizeof(int), 1, fp) != 1 ||
        fread(&nm,   sizeof(int), 1, fp) != 1 ||
        fread(&ni,   sizeof(int), 1, fp) != 1 ||
        nb < 0 || nb > MAX_BOOKS || nm < 0 || nm > MAX_MEMBERS ||
        ni < 0 || ni > MAX_LOAN_RECORDS) {
        fclose(fp);
        printf("Data file is corrupt.\n");
        return 0;
    }
    if (fread(books,   sizeof(Book),   nb, fp) != (size_t)nb ||
        fread(members, sizeof(Member), nm, fp) != (size_t)nm ||
        fread(loans,   sizeof(Loan),   ni, fp) != (size_t)ni) {
        fclose(fp);
        printf("Data file is truncated; nothing was loaded.\n");
        bookCount = memberCount = loanCount = 0;
        return 0;
    }
    fclose(fp);
    today = t; nextBookId = nbid; nextMemberId = nmid;
    bookCount = nb; memberCount = nm; loanCount = ni;
    unsavedChanges = 0;
    if (!quiet)
        printf("Loaded %d book(s), %d member(s), %d loan record(s).\n",
               bookCount, memberCount, loanCount);
    return 1;
}

static void addSampleBook(const char *t, const char *a, const char *c, int n)
{
    Book b;
    memset(&b, 0, sizeof b);
    b.id = nextBookId++;
    strncpy(b.title, t, TITLE_LEN - 1);
    strncpy(b.author, a, AUTHOR_LEN - 1);
    strncpy(b.category, c, CATEGORY_LEN - 1);
    b.copies = b.available = n;
    books[bookCount++] = b;
}

static void addSampleMember(const char *n, const char *p)
{
    Member m;
    memset(&m, 0, sizeof m);
    m.id = nextMemberId++;
    strncpy(m.name, n, NAME_LEN - 1);
    strncpy(m.phone, p, PHONE_LEN - 1);
    members[memberCount++] = m;
}

static void loadSampleData(void)
{
    if (bookCount + 8 > MAX_BOOKS || memberCount + 4 > MAX_MEMBERS) {
        printf("Not enough room for sample data.\n");
        return;
    }
    addSampleBook("The C Programming Language", "Kernighan & Ritchie", "Computing", 3);
    addSampleBook("Clean Code",                 "Robert C. Martin",    "Computing", 2);
    addSampleBook("1984",                       "George Orwell",       "Fiction",   2);
    addSampleBook("Animal Farm",                "George Orwell",       "Fiction",   1);
    addSampleBook("A Brief History of Time",    "Stephen Hawking",     "Science",   2);
    addSampleBook("Cosmos",                     "Carl Sagan",          "Science",   1);
    addSampleBook("Sapiens",                    "Yuval Noah Harari",   "History",   2);
    addSampleBook("The Hobbit",                 "J.R.R. Tolkien",      "Fantasy",   3);
    addSampleMember("Kim Minjun",  "010-1111-2222");
    addSampleMember("Lee Soyeon",  "010-3333-4444");
    addSampleMember("Park Jihoon", "010-5555-6666");
    addSampleMember("Choi Yuna",   "010-7777-8888");
    unsavedChanges = 1;
    printf("Sample data added (8 books, 4 members).\n");
}

static void resetAll(void)
{
    if (!confirm("This erases ALL books, members and loans in memory. Continue?"))
        return;
    bookCount = memberCount = loanCount = 0;
    nextBookId = nextMemberId = 1;
    today = 1;
    unsavedChanges = 1;
    printf("All data cleared (the file on disk is untouched until you save).\n");
}

static void dataMenu(void)
{
    int choice;
    do {
        printf("\n=== DATA ===\n"
               "1. Save to file\n2. Load from file\n"
               "3. Add sample data\n4. Reset everything\n0. Back\n");
        choice = readInt("Choice: ", 0, 4);
        switch (choice) {
        case 1: saveData();       break;
        case 2:
            if (!unsavedChanges || confirm("Discard unsaved changes and load?"))
                loadData(0);
            break;
        case 3: loadSampleData(); break;
        case 4: resetAll();       break;
        }
        if (choice != 0) pause_screen();
    } while (choice != 0);
}

/* ------------------------------------------------------------------ */
/* Main                                                                 */
/* ------------------------------------------------------------------ */
int main(void)
{
    int choice;

    if (loadData(1))
        printf("Previous data loaded from %s.\n", DATA_FILE);

    do {
        printf("\n==============================\n"
               "   LIBRARY MANAGEMENT SYSTEM\n"
               "   Day %d%s\n"
               "==============================\n"
               "1. Books\n2. Members\n3. Loans\n4. Reports\n5. Data (save/load)\n"
               "0. Exit\n",
               today, unsavedChanges ? "   [unsaved changes]" : "");
        choice = readInt("Choice: ", 0, 5);
        switch (choice) {
        case 1: bookMenu();   break;
        case 2: memberMenu(); break;
        case 3: loanMenu();   break;
        case 4: reportMenu(); break;
        case 5: dataMenu();   break;
        case 0:
            if (unsavedChanges && confirm("Save changes before exiting?"))
                saveData();
            printf("Goodbye!\n");
            break;
        }
    } while (choice != 0);

    return 0;
}