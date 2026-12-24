// 7.4.4, 11.5.2: every dimension of a packed or unpacked array applies its own
// declared bounds and direction, also when none of them is zero-based.
module t;
  logic [4:3][0:3] p = 8'b1010_0100;
  int              m [5:4][2:3] = '{'{11, 12}, '{21, 22}};
  int              i, j;
  initial begin
    i = 3;
    j = 1;
    $display("packed bit %b", p[i][j]);
    i = 4;
    $display("packed part %b", p[i][2:3]);
    j = 3;
    p[i][j] = 1'b1;
    $display("packed write %b", p);
    j = 2;
    $display("unpacked %0d", m[i][j]);
  end
endmodule
