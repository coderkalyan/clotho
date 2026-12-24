// 11.5.1, 6.20.2: a parameter is selected from by its declared range, or by
// [size-1:0] when it has none, with constant or variable addresses.
module t;
  localparam logic [0:7] P = 8'hB1;
  localparam             Q = 12'h5C3;
  int i = 3;
  initial begin
    $display("P %b %h", P[i], P[4:7]);
    $display("Q %b %h", Q[i], Q[11:8]);
  end
endmodule
