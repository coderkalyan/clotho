// 9.2.2.2, 6.5, 11.5.3: different processes may assign parts of one variable whose
// longest static prefixes do not overlap.
module top;
  int a = 3, b = 4;
  int i = 1, j = 2;

  int m [2];
  always_comb m[0] = a;
  assign m[1] = b;

  struct {
    int x;
    int z;
  } s;
  always_comb s.x = a;
  always_comb s.z = b;

  logic [3:0] v;
  always_comb v[0] = 1'b1;
  always_comb v[2:1] = 2'b10;
  initial v[3] = 1'b1;

  int n [3][3];
  always_comb begin
    n[1] = '{default: 0};
    n[1][i] = a;
  end
  always_comb begin
    n[2] = '{default: 0};
    n[2][j] = b;
  end

  initial begin
    #1;
    $display("array elements: %0d %0d", m[0], m[1]);
    $display("structure members: %0d %0d", s.x, s.z);
    $display("vector bits: %b", v);
    $display("variable index after a constant one: %0d %0d", n[1][1], n[2][2]);
  end
endmodule
