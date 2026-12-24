// 13.4.2, 6.21: a static queue keeps its elements from call to call, and from one
// entry of its block to the next.
module top;
  function int accum();
    int q[$];
    q.push_back(1);
    return q.size();
  endfunction

  initial begin
    $display("function %0d", accum());
    $display("function %0d", accum());
    $display("function %0d", accum());
    for (int k = 0; k < 3; k++) begin
      static int s[$];
      s.push_back(k);
      $display("block k%0d size=%0d last=%0d", k, s.size(), s[$]);
    end
  end
endmodule
