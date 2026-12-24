// 11.6.1, Table 11-21: the operand of a reduction is self-determined and the
// result is 1 bit, zero-extended to the width of the assignment.
module t;
  logic [3:0] n = 4'hF, one = 4'h1;
  logic [7:0] r;
  initial begin
    r = &n;
    $display("&1111: %b", r);
    r = ~&n;
    $display("~&1111: %b", r);
    r = ~^n;
    $display("~^1111: %b", r);
    r = |(n + one);
    $display("|(1111+0001): %b", r);
  end
endmodule
