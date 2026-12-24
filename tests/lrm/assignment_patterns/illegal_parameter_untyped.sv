// 10.8: a parameter value is an assignment-like context only if the parameter has an explicit type.
module top;
  parameter P = '{1, 2};
  initial $display("done");
endmodule
