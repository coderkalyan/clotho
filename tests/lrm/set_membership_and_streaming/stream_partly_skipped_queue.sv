// Ruling on 11.4.14.4 and 11.4.14.3: a queue whose elements take bits is resized to what is left. The elements that
// stay keep their handles, and a new one has a null handle.
class C; byte a; endclass
class H; struct { C h; byte b; } q [$]; endclass
class G; struct { C h; byte p [$]; } q [$]; endclass
module top;
  H o;
  G g;
  initial begin
    o = new;
    o.q = '{'{null, 8'h00}, '{null, 8'h00}};
    o.q[0].h = new;
    {>>{o}} = 32'h01020304;
    $display("%0d: %h %h %h %h %b", o.q.size(), o.q[0].h.a, o.q[0].b, o.q[1].b, o.q[2].b, o.q[2].h == null);
    {>>{o}} = 16'h0506;
    $display("%0d: %h %h", o.q.size(), o.q[0].h.a, o.q[0].b);
    g = new;
    {>>{g}} = 24'h010203;
    $display("%0d: %0d %h", g.q.size(), g.q[0].p.size(), g.q[0].p[2]);
    g.q[0].h = new;
    {>>{g}} = 24'h040506;
    $display("%0d: %h %0d %h", g.q.size(), g.q[0].h.a, g.q[0].p.size(), g.q[0].p[1]);
  end
endmodule
