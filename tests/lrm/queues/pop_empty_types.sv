// 7.10.2.4, 7.10.2.5, Table 7-1: a pop of an empty queue returns the value of a
// nonexistent element of its type, not the last one popped, and leaves the queue
// empty and usable. Pop 1 of each pair finds an element, pop 2 does not.
module top;
  typedef int row_t[$];
  typedef struct {
    integer n;
    string name;
  } item_t;
  class Item;
  endclass

  integer xq[$];
  int iq[$];
  string sq[$];
  real rq[$];
  Item cq[$];
  item_t tq[$];
  row_t nq[$];

  integer x;
  int i;
  string s;
  real r;
  Item c, object;
  item_t t;
  row_t row;

  function automatic void fill();
    xq.push_back(7);
    iq.push_back(7);
    sq.push_back("old");
    rq.push_back(7.5);
    cq.push_back(object);
    tq.push_back('{7, "old"});
    nq.push_back({7, 8});
  endfunction

  function automatic void show(string tag, int k);
    $display("%s %0d integer %0d", tag, k, x);
    $display("%s %0d int %0d", tag, k, i);
    $display("%s %0d string [%s]", tag, k, s);
    $display("%s %0d real %0.1f", tag, k, r);
    $display("%s %0d class is null %0d", tag, k, c == null);
    $display("%s %0d struct %0d [%s]", tag, k, t.n, t.name);
    $display("%s %0d queue size %0d", tag, k, row.size());
  endfunction

  initial begin
    object = new;
    fill();
    for (int k = 1; k <= 2; k++) begin
      x = xq.pop_front();
      i = iq.pop_front();
      s = sq.pop_front();
      r = rq.pop_front();
      c = cq.pop_front();
      t = tq.pop_front();
      row = nq.pop_front();
      show("front", k);
    end
    fill();
    for (int k = 1; k <= 2; k++) begin
      x = xq.pop_back();
      i = iq.pop_back();
      s = sq.pop_back();
      r = rq.pop_back();
      c = cq.pop_back();
      t = tq.pop_back();
      row = nq.pop_back();
      show("back", k);
    end
    $display("sizes %0d %0d %0d %0d %0d %0d %0d", xq.size(), iq.size(), sq.size(), rq.size(),
             cq.size(), tq.size(), nq.size());
  end
endmodule
