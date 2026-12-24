module top;
  int d [2][];
  initial begin
    d[1] = new[3];
    d[1][2] = 7;
    $display("%0d %0d", d[0].size(), d[1].size());
    d[0] = d[1];
    d[1][2] = 8;
    $display("%0d %0d", d[0][2], d[1][2]);
  end
endmodule
