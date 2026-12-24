// 7.4.1, 7.5: only an unpacked dimension can be dynamic; a packed one needs a range.
module test;
  bit [] p;
  bit d[];
  initial $display("%0d", d.size());
endmodule
