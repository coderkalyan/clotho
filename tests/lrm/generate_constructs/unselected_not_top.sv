// 23.3.1: a module instantiated only in a block that is not selected is still not a top-level module.
module ghost;
  initial $display("ghost ran");
endmodule

module top;
  if (0) begin : g
    ghost u();
  end
  initial $display("top ran");
endmodule
