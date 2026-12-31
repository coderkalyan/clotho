// 11.4.14.3: an unpack skips a null handle: it takes no bits for it and creates no object.
module top;
  class Leaf;
    byte v;
  endclass
  class Node;
    byte a;
    Leaf none;
    Leaf one;
    byte b;
  endclass
  Node n;
  initial begin
    n = new;
    n.one = new;
    {>>{n}} = 24'hAABBCC;
    $display("a %h one %h b %h", n.a, n.one.v, n.b);
    $display("still null %b", n.none == null);
  end
endmodule
