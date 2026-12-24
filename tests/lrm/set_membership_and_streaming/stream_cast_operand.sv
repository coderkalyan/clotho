// 11.4.14, 6.24.3: once cast to a bit-stream type, fixed or dynamic, a stream may be an operand.
module top;
  typedef bit bit_q_t [$];
  int a = 32'h11223344;
  int r;
  logic [7:0] narrow = 8'hA5;
  byte p [$] = '{8'h12, 8'h34};
  byte q [$];
  initial begin
    r = int'({<<byte{a}}) + 1;
    $display("cast to int %h", r);
    q = {<<8{bit_q_t'({<<1{p}})}};
    $display("cast to a queue of bits %0d %h %h", q.size(), q[0], q[1]);
    // Ruling on 6.24.1 with 11.4.14: a cast to a wider type aligns the stream left, as an assignment does.
    r = int'({>>{narrow}});
    $display("cast to a wider type %h", r);
  end
endmodule
