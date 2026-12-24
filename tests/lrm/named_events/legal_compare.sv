// 15.5.5.3: a legal comparison, for comparison with the illegal_compare designs.
module t;
   event a, b;
   initial
      if (a != b) $display("different");
      else $display("same");
endmodule
