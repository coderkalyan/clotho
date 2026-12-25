// 11.4.12, 10.2 (Table 10-1): as a target, a concatenation hands out its bits
// from the most significant operand down, through nested concatenations too.
module t;
  logic       a;
  logic [2:0] b;
  logic [3:0] c;
  initial begin
    {a, {b, c}} = 8'b1_010_0110;
    $display("%b %b %b", a, b, c);
  end
endmodule
