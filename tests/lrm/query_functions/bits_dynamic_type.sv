// 20.6.2: $bits shall not be used directly with a dynamically sized type.
module top;
  typedef byte bytes_t [$];
  int n;
  initial n = $bits(bytes_t);
endmodule
