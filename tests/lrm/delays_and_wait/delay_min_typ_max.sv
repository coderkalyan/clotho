// 9.4, 28.16.1: a delay control takes a min:typ:max expression. The LRM leaves to
// the tool which of the three it uses, so any of them prints the same.
`timescale 1ns/1ns
module top;
  initial begin
    #(3:5:7);
    if ($time == 3 || $time == 5 || $time == 7)
      $display("one of the three");
    else
      $display("none of the three: %0d", $time);
  end
endmodule
