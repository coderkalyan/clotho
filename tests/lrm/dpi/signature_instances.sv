// 35.5.4: signatures are compared after elaboration, so instances can disagree.
module leaf #(parameter int W = 8);
  import "DPI-C" function void per_width(input bit [W-1:0] x);
endmodule

module t;
  leaf #(8) u0();
  leaf #(16) u1();
  initial $display("illegal");
endmodule
