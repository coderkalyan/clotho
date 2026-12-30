// 10.10, 11.4.14: a stream cast to a queue is an item of an unpacked array concatenation, one element for each of its own.
module top;
  typedef byte bytes_t [$];
  byte b = 8'h01;
  logic [15:0] v = 16'h1234;
  byte q [$];
  initial begin
    q = {b, bytes_t'({<<8{v}})};
    $write("%0d:", q.size());
    foreach (q[i]) $write(" %h", q[i]);
    $write("\n");
  end
endmodule
