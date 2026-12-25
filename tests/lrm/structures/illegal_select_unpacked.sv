// 7.2.1, 11.5.1: only a packed structure can be selected from as a vector.
module t;
  struct { bit [3:0] a; bit [3:0] b; } s;
  initial $display("%b", s[3:0]);
endmodule
