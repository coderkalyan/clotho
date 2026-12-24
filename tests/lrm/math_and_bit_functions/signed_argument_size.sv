// 11.7, 20.5: the argument is evaluated on its own and the result has its
// size, so the carry is lost before the assignment widens the value.
module top;
  logic [3:0] a, b;
  logic [7:0] w;
  initial begin
    a = 4'd9;
    b = 4'd8;
    w = $unsigned(a + b);
    $display("unsigned sum %h", w);
    a = 4'd4;
    w = $signed(a + b);
    $display("signed sum %h", w);
    $display("bits %0d %0d", $bits($signed(a)), $bits($unsigned(a)));
  end
endmodule
