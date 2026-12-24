// 11.4.1, 11.4.3, 11.3.4: dividing by zero gives x, which a 2-state target stores as 0.
module top;
  int i, zero;
  integer n;
  initial begin
    zero = 0;
    i = 7;
    i /= zero;
    n = 7;
    n %= zero;
    $display("i=%0d n=%0d", i, n);
  end
endmodule
