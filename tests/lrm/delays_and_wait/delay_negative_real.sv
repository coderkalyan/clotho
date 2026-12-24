// 9.4.1, 3.14.1, by ruling: a real delay is first rounded to the precision. If the
// result is still negative, it is a huge unsigned time that never comes in practice,
// also when the delay starts at a nonzero time. If it is 0, the delay is zero.
`timescale 1ns/1ns
module whole;
  real three = -3.0, small_delay = -0.3;
  initial #three $display("-3.0 released at %0d", $time);
  initial #5 #three $display("-3.0 from 5 released at %0d", $time);
  initial #small_delay $display("-0.3 with 1ns %0d", $time);
endmodule

`timescale 1ns/100ps
module fine;
  real small_delay = -0.3, tiny = -0.04;
  initial #small_delay $display("-0.3 with 100ps released at %0d", $time);
  initial #1 #tiny $display("-0.04 with 100ps %0d", $time);
endmodule

module top;
  whole w ();
  fine f ();
  initial begin
    #(64'd5_000_000_000) $display("others still waiting");
    $finish;
  end
endmodule
