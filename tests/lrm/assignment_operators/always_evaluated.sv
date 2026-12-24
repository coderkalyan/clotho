// 11.3.5: other operators evaluate every operand, even when the result does not depend on it.
module top;
  int a, b, y;
  initial begin
    y = 0 & a++;
    $display("y=%0d a=%0d", y, a);
    y = b++ * 0;
    $display("y=%0d b=%0d", y, b);
  end
endmodule
