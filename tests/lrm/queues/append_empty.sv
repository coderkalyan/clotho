// 7.10.1, 20.7: the right bound of an empty queue is -1, so element $+1 is
// element 0 and writing it is legal.
module top;
  int q[$];
  int p[$];

  initial begin
    q[$+1] = 5;
    $display("dollar %0d: %0d", q.size(), q[0]);
    p[0] = 6;
    $display("zero %0d: %0d", p.size(), p[0]);
  end
endmodule
