// A.10 footnote 24: an unsized packed dimension is permitted only in a DPI import.
module t;
  function void f(input bit [] a); endfunction
  initial $display("illegal");
endmodule
