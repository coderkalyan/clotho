// A range whose left bound is greater than its right bound contains no values (11.4.13).
module t;
  class Other;
    rand bit [3:0] x;
    constraint c { x inside {[5:3], 9}; }
  endclass

  class Only;
    rand bit [3:0] x;
    constraint c { x inside {[5:3]}; }
  endclass

  Other a;
  Only b;
  bit always_nine;

  initial begin
    a = new;
    b = new;
    always_nine = 1;
    repeat (100) if (a.randomize() != 1 || a.x != 9) always_nine = 0;
    $display("empty range and 9 gives 9: %0d", always_nine);
    $display("empty range alone returned %0d", b.randomize());
  end
endmodule
