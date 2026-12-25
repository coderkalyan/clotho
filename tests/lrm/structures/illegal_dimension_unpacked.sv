// 7.2 (footnote 17): a packed dimension needs the packed keyword.
module t;
  struct { bit [3:0] a; bit [3:0] b; } [1:0] s;
endmodule
