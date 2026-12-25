// 7.10.1, Table 7-1: what a read of a nonexistent element gives depends on the
// element type. An enumeration gives the value of its base type, even when no
// member has it. Each queue holds one element, and element 3 is read.
module top;
  typedef enum {RED = 1, BLUE = 2} color_t;
  typedef int row_t[$];
  typedef integer pair_t[2];
  class Item;
  endclass

  int iq[$] = {7};
  string sq[$] = {"old"};
  real rq[$] = {7.0};
  color_t eq[$] = {BLUE};
  Item cq[$];
  row_t nq[$] = '{ '{7} };
  pair_t pq[$] = '{ '{7, 7} };

  int i = 7;
  string s = "old";
  real r = 7.0;
  color_t e = BLUE;
  Item c;
  row_t row = {7};
  pair_t pair = '{7, 7};

  initial begin
    c = new;
    cq.push_back(c);
    i = iq[3];
    s = sq[3];
    r = rq[3];
    e = eq[3];
    c = cq[3];
    row = nq[3];
    pair = pq[3];
    $display("int %0d", i);
    $display("string [%s]", s);
    $display("real %0.1f", r);
    $display("enum %0d", int'(e));
    $display("class is null %0d", c == null);
    $display("queue size %0d", row.size());
    $display("size of the element %0d", nq[3].size());
    $display("fixed array %0d %0d", pair[0], pair[1]);
  end
endmodule
