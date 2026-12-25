// A queue's size and first element are monitored through every operation that changes them.
module top;
  int q [$];

  initial begin
    q = '{5};
    $monitor("%0d: first=%0d size=%0d", $time, q[0], q.size());
    #10 q.push_back(6);
    #10 q.push_front(4);
    #10 q[2] = 9;
    #10 $finish;
  end
endmodule
