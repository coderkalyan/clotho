// The legal twin of rows_without_with: the expression is an int (7.12.1).
module top;
  int m[2][3] = '{'{1, 2, 3}, '{4, 0, 0}};
  initial $display("size %0d", m.max(row) with (row[0]).size());
endmodule
