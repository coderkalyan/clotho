module top;
  bit signed [31:0] busA [7:0];
  int busB [1:0];
  int i;
  initial begin
    for (i = 0; i < 8; i++) busA[i] = i * 11;
    busB = busA[7:6];
    $display("%0d %0d", busB[1], busB[0]);
    busA[2:1] = busB;
    $display("%0d %0d %0d %0d", busA[3], busA[2], busA[1], busA[0]);
  end
endmodule
