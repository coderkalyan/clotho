// 20.6.2: $bits shall not enclose a function that returns a dynamically sized type.
module top;
  typedef byte bytes_t [$];
  int n;
  function automatic bytes_t two();
    bytes_t v;
    v = '{8'h11, 8'h22};
    return v;
  endfunction
  initial n = $bits(two());
endmodule
