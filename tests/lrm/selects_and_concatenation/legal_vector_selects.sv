// 11.5.1: the legal forms next to the illegal_select_* designs.
module t;
  localparam real R = 1.0;
  real        x = 2.0;
  logic       s = 1'b1;
  logic [7:0] d = 8'hA5;
  logic [0:7] u = 8'hA5;
  int         i = 2;
  logic [3:0] y;
  initial begin
    y = d[6:3];
    $display("%b", y);
    y = u[3:6];
    $display("%b", y);
    y = d[i];
    $display("%b", y);
    y = d[0 +: 1];
    $display("%b", y);
    y = {d + u}[3:0];
    $display("%b", y);
    y = s;
    $display("%b", y);
    y = x;
    $display("%b", y);
    y = R;
    $display("%b", y);
  end
endmodule
