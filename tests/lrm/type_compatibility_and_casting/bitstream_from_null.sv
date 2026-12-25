// A null handle gives no bits, so a queue filled from it is empty.
module top;
  typedef byte bytes_t [$];
  class C;
    byte a = 1;
  endclass
  C o;
  bytes_t q;
  initial begin
    q = '{5, 6};
    q = bytes_t'(o);
    $display("size %0d", q.size());
  end
endmodule
