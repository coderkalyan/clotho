// A.8.4: a range is the last part of a select; no index can follow it.
module t;
  logic [3:0][7:0] p = 32'h1122_3344;
  logic            threed [0:1][0:1][0:7];
  logic [15:0]     y;
  initial begin
    threed[1][1][3] = 1'b1;
    y = p[2:1][0];
    $display("%h", y);
    y = p[2][7:4];
    $display("%h", y);
    y = threed[1][1][3];
    $display("%h", y);
  end
endmodule
