// Item 0 of a dynamic array or queue is the most significant part of the stream, and a
// dynamically sized destination takes the size of the stream each time.
module top;
  typedef byte bytes_t [$];
  int d [];
  bytes_t q;
  initial begin
    d = '{32'h01020304, 32'h05060708};
    q = bytes_t'(d);
    $write("queue %0d:", q.size());
    foreach (q[i]) $write(" %h", q[i]);
    $display;
    $display("longint %h", longint'(q));
    d = '{32'h0A0B0C0D};
    q = bytes_t'(d);
    $write("shorter %0d:", q.size());
    foreach (q[i]) $write(" %h", q[i]);
    $display;
  end
endmodule
