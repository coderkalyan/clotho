// 11.4.14.3, 11.4.14.4: a queue in a nested object is the greedy item; the outer members after it keep their bits.
module top;
  class Inner;
    byte q [$];
  endclass
  class Outer;
    byte a;
    Inner h;
    byte c;
  endclass
  Outer o;
  Inner kept;
  initial begin
    o = new;
    kept = new;
    o.h = kept;
    {>>{o}} = 40'h1122334455;
    $display("a %h c %h", o.a, o.c);
    $write("inner %0d:", kept.q.size());
    foreach (kept.q[i]) $write(" %h", kept.q[i]);
    $write("\n");
    $display("same object %b", o.h == kept);
  end
endmodule
