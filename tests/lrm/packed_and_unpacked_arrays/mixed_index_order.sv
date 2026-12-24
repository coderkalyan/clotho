module top;
  bit [1:5][1:6] v4 [1:7][1:8];
  int a, b, n;
  initial begin
    v4[7][8][5][6] = 1'b1;
    v4[1][2][1] = 6'h3F;
    $display("%h %h", v4[7][8], v4[1][2]);
    for (a = 1; a <= 7; a++)
      for (b = 1; b <= 8; b++)
        if (v4[a][b] != 0) n++;
    $display("%0d", n);
  end
endmodule
