// 6.20.1: a module with a parameter that has no default is not implicitly instantiated.
module never #(parameter int W);
  initial $display("never");
endmodule
module top;
  initial $display("top");
endmodule
