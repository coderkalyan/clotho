// 9.4.1, by ruling: a real delay that is not a number is a zero delay, and an
// infinite one never ends.
`timescale 1ns/1ns
module top;
  real not_a_number = $bitstoreal(64'h7FF8_0000_0000_0000);
  real infinite = $bitstoreal(64'h7FF0_0000_0000_0000);
  initial #3 #not_a_number $display("not a number %0d", $time);
  initial #infinite $display("infinity released at %0d", $time);
  initial begin
    #(64'd5_000_000_000) $display("infinity still waiting");
    $finish;
  end
endmodule
