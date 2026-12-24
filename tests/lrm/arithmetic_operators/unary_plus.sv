// 11.4.3, Table 11-21: +m is the same as m; its operand stays in the context
// and keeps its sign.
module test;
  logic        [3:0] a = 4'd15, b = 4'd1;
  logic signed [3:0] m1 = -4'sd1;
  logic [7:0] r;
  initial begin
    r = +(a + b);
    $display("+(15 + 1) = %h", r);
    r = +m1;
    $display("+(-1) = %h", r);
  end
endmodule
