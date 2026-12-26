// If the right side of an implication cannot hold, its left side is false, and the call
// succeeds (18.5.5).
module t;
  class C;
    rand bit s;
    rand bit [2:0] d;
    constraint c { s -> d == 0; }
    constraint nonzero { d != 0; }
  endclass

  C c;
  bit failed, s_set;

  initial begin
    c = new;
    repeat (100) begin
      if (c.randomize() != 1) failed = 1;
      if (c.s) s_set = 1;
    end
    $display("failed: %0d", failed);
    $display("s was 1: %0d", s_set);
  end
endmodule
