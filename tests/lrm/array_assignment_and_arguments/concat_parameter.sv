module top;
  localparam int P [1:3] = {1, 2, 3};
  localparam int R [0:4] = {P, 4, 5};
  initial begin
    $display("%0d %0d %0d", P[1], P[2], P[3]);
    $display("%0d %0d %0d %0d %0d", R[0], R[1], R[2], R[3], R[4]);
    $finish;
  end
endmodule
