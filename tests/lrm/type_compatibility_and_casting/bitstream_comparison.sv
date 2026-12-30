// 6.24.3, 11.2.2: a cast to an unpacked type is an aggregate expression, so it can be compared as a whole.
module top;
  typedef byte bytes_t [$];
  bytes_t q = '{8'h12, 8'h34};
  logic [15:0] v = 16'h1234;
  initial begin
    $display("same %b", bytes_t'(v) == q);
    v = 16'h1235;
    $display("changed %b", bytes_t'(v) == q);
  end
endmodule
