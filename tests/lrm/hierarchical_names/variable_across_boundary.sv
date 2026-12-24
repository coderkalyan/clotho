// 23.9: the search for a variable by its simple name stops at the module boundary.
module leaf;
  initial begin
    #1;
    $display("%0d", i);
  end
endmodule

module top;
  int i = 1;
  leaf l();
endmodule
