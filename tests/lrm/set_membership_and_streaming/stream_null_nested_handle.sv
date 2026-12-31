// 11.4.14.1: a null handle inside an object is skipped, and the members after it still follow.
module top;
  class Leaf;
    byte v = 8'h22;
  endclass
  class Node;
    byte a = 8'h11;
    Leaf none;
    Leaf one;
    byte b = 8'h33;
  endclass
  Node n;
  byte q [$];
  initial begin
    n = new;
    n.one = new;
    q = {>>{n}};
    $write("%0d:", q.size());
    foreach (q[i]) $write(" %h", q[i]);
    $write("\n");
  end
endmodule
