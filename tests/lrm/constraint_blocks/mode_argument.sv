// The argument of constraint_mode() is of type bit, so 2 is truncated to 0, which is OFF
// (18.9).
module t;
  class C;
    rand bit [7:0] x;
    constraint c { x == 200; }
  endclass

  C c;

  initial begin
    c = new;
    c.c.constraint_mode(2);
    $display("mode %0d", c.c.constraint_mode());
  end
endmodule
