// 23.9, 27.5: a block that is not selected can refer to a name that is not declared.
module top;
  if (0) begin : g
    initial $display("%0d", undeclared);
  end
  initial $display("done");
endmodule
