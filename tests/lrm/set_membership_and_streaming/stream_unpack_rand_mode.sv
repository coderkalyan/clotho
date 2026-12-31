// 11.4.14.3: only declared properties are streamed; random modes take no bits and do not change.
module top;
  class C;
    rand byte a;
    rand byte b;
  endclass
  C o;
  byte q [$];
  initial begin
    o = new;
    o.a.rand_mode(0);
    {>>{o}} = 16'h1234;
    $display("members %h %h", o.a, o.b);
    $display("modes %0d %0d", o.a.rand_mode(), o.b.rand_mode());
    q = {>>{o}};
    $display("packed %0d", q.size());
  end
endmodule
