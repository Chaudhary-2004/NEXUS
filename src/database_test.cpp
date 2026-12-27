#include "database/database.h"

#include <iostream>

using namespace std;

int main()
{
    try
    {
        Database db;

        db.connect();

        db.test_connection();
    }
    catch (const exception& e)
    {
        cerr << "Error: " << e.what() << endl;
        return 1;
    }

    return 0;
}