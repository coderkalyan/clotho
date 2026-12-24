// 26.2: a package appears only at the outermost level of the source text.
module top;
  package q; int n; endpackage
  initial $display("done");
endmodule
