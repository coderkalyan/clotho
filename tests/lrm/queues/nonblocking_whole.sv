// 10.4.2: a nonblocking assignment to a whole static queue is legal; only its
// elements may not be written that way.
module top;
  int q[$] = {1};

  initial begin
    q <= {4, 5};
    $display("before %0d: %0d", q.size(), q[0]);
    #1 $display("after %0d: %0d %0d", q.size(), q[0], q[1]);
  end
endmodule
