module top;
  int m [3][3] = '{'{1, 2, 3}, '{4, 5, 6}, '{7, 8, 9}};
  int t [2][2];
  initial begin
    t = m[0:1][0:1];
    $display("%0d", t[0][0]);
  end
endmodule
