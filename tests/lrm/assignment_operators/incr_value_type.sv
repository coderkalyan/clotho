// 11.4.2, 11.3.6: the value has the type of the operand: ++n wraps at 4 bits, sb++ stays signed.
module top;
  logic [3:0] n;
  byte sb;
  int y;
  initial begin
    n = 15;
    y = ++n;
    $display("y=%0d n=%0d", y, n);
    sb = -2;
    y = sb++;
    $display("y=%0d sb=%0d", y, sb);
  end
endmodule
