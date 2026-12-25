// 23.9, 27.5: a block that is not selected can instantiate a module that does not exist.
module top;
  if (0) begin : g
    nosuch u();
  end
  initial $display("done");
endmodule
