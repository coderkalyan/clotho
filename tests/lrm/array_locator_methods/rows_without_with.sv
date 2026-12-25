// The elements of a two-dimensional array are rows, which have no < (7.12.1, 11.2.2).
module top;
  int m[2][3] = '{'{1, 2, 3}, '{4, 0, 0}};
  initial $display("size %0d", m.max().size());
endmodule
