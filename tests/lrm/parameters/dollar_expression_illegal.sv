// 6.20.7: outside a queue select, $ may be used only as an entire expression.
module top;
  parameter int P = $ + 1;
endmodule
