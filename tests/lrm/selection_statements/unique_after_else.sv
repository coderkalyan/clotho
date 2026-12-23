// 12.4.2: unique may not be repeated after an else of the series.
module top;
  logic a = 0, b = 1;
  initial
    unique if (a) $display("a"); else unique if (b) $display("b");
endmodule
