// A dynamic item inside a nested struct leaves room for the fixed-size items outside it.
module top;
  typedef struct {byte a; byte q [$];} inner_t;
  typedef struct {inner_t inner; shortint tail; byte rest [];} outer_t;
  byte src [];
  outer_t o;
  initial begin
    src = '{1, 2, 3, 4, 5, 6};
    o = outer_t'(src);
    $display("a %h", o.inner.a);
    $write("q %0d:", o.inner.q.size());
    foreach (o.inner.q[i]) $write(" %h", o.inner.q[i]);
    $display;
    $display("tail %h", o.tail);
    $display("rest %0d", o.rest.size());
  end
endmodule
