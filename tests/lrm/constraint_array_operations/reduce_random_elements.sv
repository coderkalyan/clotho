// Over random elements `item.index` is the declared index (7.12.4), a reduction can hold one
// over the rows of the array (7.12.3, 18.5.7.2), and `item` can be a packed structure.
module t;
  typedef struct packed {
    bit [1:0] t;
    bit [3:0] v;
  } entry_t;

  class C;
    rand bit [3:0] a[1:-1];
    rand bit [3:0] m[2][2];
    rand entry_t s[2];
    constraint index { a.sum() with (item.index == -1 ? int'(item) : 0) == 9; }
    constraint rows { m.sum() with (item.sum() with (int'(item))) == 20; }
    constraint fields { s.sum() with (int'(item.v)) == 9; }
  endclass

  C c = new;
  bit failed, wrong;

  initial begin
    repeat (50) begin
      if (c.randomize() != 1) failed = 1;
      if (c.a[-1] != 9) wrong = 1;
      if (int'(c.m[0][0]) + int'(c.m[0][1]) + int'(c.m[1][0]) + int'(c.m[1][1]) != 20) wrong = 1;
      if (int'(c.s[0].v) + int'(c.s[1].v) != 9) wrong = 1;
    end
    $display("failed: %0d, wrong: %0d", failed, wrong);
  end
endmodule
