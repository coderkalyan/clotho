// 6.24.3: a class is a bit-stream type only if all its properties are.
module top;
  class C;
    byte a;
    real r;
  endclass
  typedef byte bytes_t [$];
  C c = new;
  bytes_t q;
  initial begin
    q = bytes_t'(c);
  end
endmodule
