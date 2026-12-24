// 20.7: at run time the dimension expression may be a variable. A dimension that
// the array does not have gives x.
module top;
  logic [3:0][2:1] n [1:5][2:8];
  initial begin
    for (int d = -1; d <= 5; d++) begin
      $display("%0d: left %0d right %0d low %0d high %0d increment %0d size %0d", d,
               $left(n, d), $right(n, d), $low(n, d), $high(n, d),
               $increment(n, d), $size(n, d));
    end
  end
endmodule
