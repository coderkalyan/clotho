module t;
  real r = 1.5;
  logic [3:0] a = 4'b0110;
  logic [3:0] b = 4'b0011;
  initial begin
    $display("%b", ~a);
    $display("%b", &a);
    $display("%b", a | b);
    $display("%b", a << b);
    $display("%b", r == r);
    $display("%b", a === a);
    $display("%b", a ==? b);
  end
endmodule
