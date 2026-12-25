module top;
  event e [2][2];
  int i, j;
  initial begin
    i = 1;
    $display("valid %b", e[0][i] == null);
    i = 2;
    j = -1;
    $display("invalid %b %b", e[0][i] == null, e[1][j] == null);
  end
endmodule
