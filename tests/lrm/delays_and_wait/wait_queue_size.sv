// 9.4.2: a change of the size of a queue causes a condition that calls its size
// method to be evaluated again, also when a method makes the change.
`timescale 1ns/1ns
module top;
  int q[$];
  initial begin
    #1 q.push_back(7);
    #1 q.push_back(8);
  end
  initial wait (q.size() == 2) $display("%0d", $time);
endmodule
