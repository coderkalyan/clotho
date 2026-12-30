// Ruling on 11.4.14.4: two handles count as one variable for what is set aside or reversed, but a range reads the
// object that its handle refers to.
module top;
  class C;
    byte n;
  endclass
  C h1, h2;
  byte q [$];
  byte f [0:1];
  initial begin
    h1 = new;
    h2 = new;
    h1.n = 1;
    h2.n = 0;
    {>>{q, h1.n, f with [0 +: h2.n]}} = 24'h31_32_05;
    $display("rest: q %0d: %h %h h1 %h h2 %h f %h %h", q.size(), q[0], q[1], h1.n, h2.n, f[0], f[1]);
    h2.n = 1;
    {<<8{h1.n, f with [0 +: h2.n]}} = 16'hA1_02;
    $display("reversed: h1 %h h2 %h f %h %h", h1.n, h2.n, f[0], f[1]);
  end
endmodule
