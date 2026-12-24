// 5.9, 7.6: a dynamic array or queue of bytes takes one element per character of a
// string literal; "" is one zero character (11.10.3).
module t;
  byte d [];
  byte q [$];
  initial begin
    d = "ABC";
    $display("dynamic %0d: %h %h %h", d.size(), d[0], d[1], d[2]);
    d = "";
    $display("empty %0d: %h", d.size(), d[0]);
    q = "DE";
    $display("queue %0d: %h %h", q.size(), q[0], q[1]);
  end
endmodule
