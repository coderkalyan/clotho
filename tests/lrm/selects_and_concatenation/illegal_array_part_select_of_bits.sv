// 11.5.2: an unpacked dimension of single bits is not a vector, so it has no
// part-select.
module t;
  logic [3:0][7:0] p = 32'h1122_3344;
  logic            threed [0:1][0:1][0:7];
  logic [15:0]     y;
  initial begin
    threed[1][1][3] = 1'b1;
    y = p[2:1];
    $display("%h", y);
    y = p[2][7:4];
    $display("%h", y);
    y = threed[1][1][3:0];
    $display("%h", y);
  end
endmodule
