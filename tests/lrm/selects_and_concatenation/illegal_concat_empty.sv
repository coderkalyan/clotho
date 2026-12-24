// 10.10, A.8.1: empty braces are an unpacked array concatenation and are not
// allowed inside a vector concatenation, not even as an operand of size zero.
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
    r = {u[0], u[1], a};
    $display("%h", r);
    r = {a, {}};
    $display("%h", r);
  end
endmodule
