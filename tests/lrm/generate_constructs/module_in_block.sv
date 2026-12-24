// 27.3 footnote 35: a generate block cannot declare a module, an interface or a program.
module top;
  if (1) begin : g module n; endmodule end
endmodule
