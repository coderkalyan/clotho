// 10.4.2: a queue is a dynamically sized array.
module top;
  int q [$];

  initial begin
    q.push_back(5);
    q[0] <= 1;
  end
endmodule
