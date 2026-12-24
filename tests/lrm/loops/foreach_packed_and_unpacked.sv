// 12.7.3, 20.7: loop variables map to the unpacked dimensions and then to the
// packed ones; the dimension with no variable (here [1:0]) is not iterated.
module t;
  bit [1:0][2:1] b [6:5][2];

  initial
    foreach (b[q, r, , s]) $display("%0d %0d %0d", q, r, s);
endmodule
