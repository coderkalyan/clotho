// Ruling on 11.4.14.1 with 8.9: a static property is not part of the object, so it is neither packed nor unpacked.
module top;
  class C;
    static byte s = 8'h09;
    byte a = 8'h01;
    byte b = 8'h02;
  endclass
  C c;
  byte q [$];
  initial begin
    c = new;
    q = {>>{c}};
    $display("packed %0d: %h %h", q.size(), q[0], q[1]);
    {>>{c}} = 16'h0304;
    $display("unpacked %h %h static %h", c.a, c.b, C::s);
  end
endmodule
