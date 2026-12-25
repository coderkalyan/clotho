module t;
  logic [3:0] a[2] = '{4'd1, 4'd2};
  logic [3:0] b[2] = '{4'd1, 4'd3};
  logic [3:0] c[3] = '{4'd1, 4'd2, 4'd3};
  logic [3:0] d[] = '{4'd1, 4'd2};
  logic one = 1'b1;
  initial begin
    $display("%b", a[0] & b[0]);
    $display("%b", |a[0]);
    $display("%b", a[0] < b[0]);
    $display("%b", a[0] && b[0]);
    $display("%b", !a[0]);
    $display("%b", a[0] ==? b[0]);
    $display("%b", a == b);
    $display("%b", c == c);
    $display("%b", d == d);
    a = one ? a : b;
    $display("%0d %0d", a[0], a[1]);
  end
endmodule
