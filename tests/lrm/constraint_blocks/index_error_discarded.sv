// A constraint discards an error beside a deciding operand in either order, also in an index
// (18.5.12).
module t;
  class Item;
    bit n;
  endclass

  class C;
    Item h;
    bit one = 1;
    rand bit [1:0] a[2];
    constraint c { a[(h.n == 1) || one] == 2; a[one || (h.n == 1)] == 2; }
  endclass

  C c = new;
  bit failed, wrong;

  initial begin
    repeat (20) begin
      if (!c.randomize()) failed = 1;
      if (c.a[1] != 2) wrong = 1;
    end
    $display("failed: %0d, wrong: %0d", failed, wrong);
  end
endmodule
