// Ruling on 6.24.3: the bit-stream types are defined recursively, and an interface class is none of them.
module top;
  typedef byte bytes_t [$];
  interface class Shape; endclass
  class O; byte x; Shape i; endclass
  O o;
  bytes_t q;
  initial begin
    o = new;
    q = bytes_t'(o);
  end
endmodule
