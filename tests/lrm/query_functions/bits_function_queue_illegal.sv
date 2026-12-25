// 20.6.2: $bits cannot enclose a function that returns a dynamically sized type.
module top;
  typedef int q_t[$];
  function automatic q_t f();
    q_t r;
    r.push_back(1);
    return r;
  endfunction
  initial $display("%0d", $bits(f()));
endmodule
