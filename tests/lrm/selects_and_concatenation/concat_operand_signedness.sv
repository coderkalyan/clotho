// 11.8.1: a self-determined operand keeps its own sign, so the shift inside
// the braces is arithmetic although the surrounding expression is unsigned.
module t;
  logic signed [3:0] s = 4'b1000;
  logic        [7:0] r;
  initial begin
    r = {s >>> 1} | 8'h00;
    $display("%b", r);
  end
endmodule
