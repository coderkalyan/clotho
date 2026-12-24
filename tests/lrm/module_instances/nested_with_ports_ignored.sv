// 23.4: a nested module with ports that is not instantiated is ignored.
module top;
  module inner(input logic a);
    initial #1 $display("inner runs");
  endmodule
  initial #2 $display("done");
endmodule
