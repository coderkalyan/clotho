// 11.5.1: the first bound must address the more significant bit; in a [7:0]
// vector that is the higher address.
module t;
  localparam real R = 1.0;
  real        x = 2.0;
  logic       s = 1'b1;
  logic [7:0] d = 8'hA5;
  logic [0:7] u = 8'hA5;
  int         i = 2;
  logic [3:0] y;
  initial begin
    y = d[3:6];
    $display("%b", y);
  end
endmodule
