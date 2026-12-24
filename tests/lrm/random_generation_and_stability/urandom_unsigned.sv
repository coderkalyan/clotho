// 18.13.1: $urandom returns an unsigned 32-bit number, so it zero-extends.
module top;
  longint l;
  int     negative;
  bit     above_int_max;

  initial begin
    repeat (100) begin
      l = $urandom;
      if (l < 0) negative++;
      if (l > 64'sh7FFF_FFFF) above_int_max = 1;
    end
    $display("negative=%0d", negative);
    $display("above the largest int: %b", above_int_max);
  end
endmodule
