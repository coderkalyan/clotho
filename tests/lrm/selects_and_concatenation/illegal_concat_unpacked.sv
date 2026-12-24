// 11.3 (Table 11-1): an unpacked array is not integral, so it is not an
// operand of a vector concatenation.
module t;
  real         x = 5.0;
  logic [3:0]  u [0:1];
  logic [3:0]  a = 4'h3;
  logic [35:0] r;
  initial begin
    u[0] = 4'h1;
    u[1] = 4'h2;
    r = {int'(x), a};
    $display("%h", r);
    r = {u, a};
    $display("%h", r);
    r = {a, {a}};
    $display("%h", r);
  end
endmodule
