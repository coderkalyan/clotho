// A queue is not equivalent to a dynamic array, so it cannot be passed by reference as one.
module top;
  int q [$];
  function automatic int count(ref int v []);
    return v.size();
  endfunction
  initial begin
    $display("count %0d", count(q));
  end
endmodule
