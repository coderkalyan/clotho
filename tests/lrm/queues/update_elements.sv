// 7.10.4: dropping the first element and inserting one by assignment, with string,
// struct and queue elements.
module top;
  typedef struct {
    int n;
    string name;
  } item_t;
  typedef int row_t[$];

  string sq[$] = {"a", "b", "c"};
  string s = "new";
  item_t tq[$] = '{ '{1, "a"}, '{2, "b"}, '{3, "c"} };
  item_t t = '{9, "new"};
  row_t nq[$] = '{ '{1}, '{2, 2}, '{3, 3, 3} };
  row_t row = {8, 9};
  int pos = 1;

  function void show(string tag);
    $write("%s strings %0d:", tag, sq.size());
    for (int i = 0; i < sq.size(); i++) $write(" %s", sq[i]);
    $write("\n%s structs %0d:", tag, tq.size());
    for (int i = 0; i < tq.size(); i++) $write(" (%0d %s)", tq[i].n, tq[i].name);
    $write("\n%s queues %0d:", tag, nq.size());
    for (int i = 0; i < nq.size(); i++) begin
      $write(" (");
      for (int j = 0; j < nq[i].size(); j++) $write(" %0d", nq[i][j]);
      $write(" )");
    end
    $write("\n");
  endfunction

  initial begin
    sq = sq[1:$];
    tq = tq[1:$];
    nq = nq[1:$];
    show("dropped");
    sq = {sq[0:pos-1], s, sq[pos:$]};
    tq = {tq[0:pos-1], t, tq[pos:$]};
    nq = {nq[0:pos-1], row, nq[pos:$]};
    show("inserted");
  end
endmodule
