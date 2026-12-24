// 11.3.6: a compound assignment yields the new value, cast to the type of the target.
module top;
  logic [3:0] n;
  int y;
  initial begin
    n = 14;
    y = (n += 3);
    $display("y=%0d n=%0d", y, n);
  end
endmodule
