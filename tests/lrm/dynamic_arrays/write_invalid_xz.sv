// 7.4.5: a write with any x or z bit in the index does nothing.
module test;
  int d[];
  logic [3:0] i;
  initial begin
    d = new[2];
    d[0] = 1;
    d[1] = 2;
    i = 4'b000x;
    d[i] = 9;
    $display("%0d %0d", d[0], d[1]);
    i = 4'b000z;
    d[i] = 9;
    $display("%0d %0d", d[0], d[1]);
  end
endmodule
