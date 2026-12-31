// The first argument renames the iterator and the second its index method, which leaves the
// name index to a member of the element (7.12, 7.12.4).
module t;
  typedef struct packed {
    bit [3:0] index;
    bit [3:0] v;
  } entry;

  class C;
    rand int renamed, both;
    entry s[2] = '{8'h51, 8'h72};
    constraint c {
      renamed == s.sum(e) with (int'(e.v));
      both == s.sum(e, pos) with (int'(e.index) * 10 + e.pos);
    }
  endclass

  C c;
  int ret;

  initial begin
    c = new;
    ret = c.randomize();
    $display("returned %0d", ret);
    $display("iterator renamed: %0d", c.renamed);
    $display("index method renamed: %0d", c.both);
  end
endmodule
