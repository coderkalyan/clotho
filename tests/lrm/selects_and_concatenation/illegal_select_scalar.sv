// 11.5.1: a scalar cannot be selected from, although it has one bit.
module t;
  localparam real R = 1.0;
  real        x = 2.0;
  logic       s = 1'b1;
  logic [7:0] d = 8'hA5;
  logic [0:7] u = 8'hA5;
  int         i = 2;
  logic [3:0] y;
  initial begin
    y = s[0];
    $display("%b", y);
  end
endmodule
