// 6.24.3: a string and a queue of bytes convert into each other, one element for each character.
module top;
  typedef byte bytes_t [$];
  bytes_t q = '{8'h68, 8'h69};
  string s;
  initial begin
    s = string'(q);
    $display("to string %s %0d", s, s.len());
    s = "hey";
    q = bytes_t'(s);
    $write("to queue %0d:", q.size());
    foreach (q[i]) $write(" %h", q[i]);
    $write("\n");
  end
endmodule
