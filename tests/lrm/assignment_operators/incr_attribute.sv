// A.8.3: an attribute can stand between ++ or -- and its operand, on either side.
module top;
  int i, y;
  initial begin
    i = 5;
    y = ++ (* note *) i;
    $display("y=%0d i=%0d", y, i);
    y = i (* note *) --;
    $display("y=%0d i=%0d", y, i);
  end
endmodule
