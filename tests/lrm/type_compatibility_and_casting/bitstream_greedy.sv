// The first dynamically sized item takes all that the fixed-size items leave; later ones are empty.
module top;
  typedef struct {
    byte head;
    byte body [$];
    shortint tail;
    byte rest [];
  } packet_t;
  byte src [];
  packet_t p;
  initial begin
    src = '{1, 2, 3, 4, 5, 6};
    p = packet_t'(src);
    $display("head %h", p.head);
    $write("body %0d:", p.body.size());
    foreach (p.body[i]) $write(" %h", p.body[i]);
    $display;
    $display("tail %h", p.tail);
    $display("rest %0d", p.rest.size());
  end
endmodule
