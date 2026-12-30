// The index limit applies to the value of the index expression, and a select after a random
// index applies to the element (18.5.7.1).
module t;
  class Sum;
    rand bit [2:0] i;
    bit [3:0] a[4] = '{5, 1, 5, 2};
    constraint c { a[i + 1] == 5; }
  endclass

  class Bit;
    rand bit [2:0] i;
    bit [3:0] a[4] = '{5, 1, 5, 2};
    constraint c { a[i][0] == 0; }
  endclass

  Sum s = new;
  Bit b = new;
  bit bad;

  initial begin
    repeat (100) if (!s.randomize() || s.i != 1 || !b.randomize() || b.i != 3) bad = 1;
    $display("bad: %0d", bad);
  end
endmodule
