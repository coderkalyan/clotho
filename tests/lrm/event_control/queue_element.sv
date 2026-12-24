// 9.4.2: q[0] changes value when a method puts a different value at the front,
// though no element is written.
module top;
  int q [$] = '{1, 2};

  always @(q[0]) $display("change at %0d", $time);

  initial begin
    #1 q.push_back(3);         // 1 2 3
    #1 q.push_front(7);        // 7 1 2 3
    #1 void'(q.pop_back());    // 7 1 2
    #1 void'(q.pop_front());   // 1 2
  end
endmodule
