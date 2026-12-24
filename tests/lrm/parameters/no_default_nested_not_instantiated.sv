// 6.20.1, 23.4: a nested module is implicitly instantiated, but not when a parameter has no default.
module top;
  module never #(parameter int W);
    initial $display("never");
  endmodule
  module plain;
    initial #1 $display("plain");
  endmodule
  initial $display("top");
endmodule
