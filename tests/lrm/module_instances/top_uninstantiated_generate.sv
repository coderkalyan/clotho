// 23.3.1: a module named in an instantiation is not a top-level module, even if
// the instantiation is in a generate block that is not itself instantiated.
module child;
  initial $display("child runs");
endmodule

module top;
  if (0) begin : off
    child c();
  end
  initial #1 $display("top runs");
endmodule
