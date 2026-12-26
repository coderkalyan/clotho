// LRM 10.6.1, 10.6.2, 9.4.5, 4.9.4: a `force` or a procedural `assign` overrides the update of a
// nonblocking assignment with intra-assignment timing if it is active when the update is
// performed, whatever it was when the statement executed. Each target of one assignment is
// overridden on its own.
class C;
  static int s = 1;
endclass

module top;
  typedef struct { int a; int b; } pair;
  int x = 1, y = 1, z = 1, w = 1, u = 1, r = 0, d = 0;
  logic [3:0] v = 0;
  logic q = 0;
  event e;
  pair p = '{7, 8};
  C c = new;

  initial begin
    force x = 9;
    x <= #1 2;
    x <= @(e) 3;
    #2 -> e;
    #1 $display("held %0d", x);
    release x;
    #1 $display("released later %0d", x);

    force x = 5;
    x <= #3 4;
    x <= repeat (2) @(e) 6;
    #1 release x;
    -> e;
    #1 $display("released before %0d", x);
    #2 $display("delay %0d", x);
    -> e;
    #1 $display("event %0d", x);

    // The Active region comes before the update of the same time.
    force x = 9;
    x <= #1 1;
    #1 release x;
    #1 $display("released at its time %0d", x);
    x <= #1 2;
    #1 force x = 9;
    #1 release x;
    $display("forced at its time %0d", x);

    assign y = 9;
    y <= #1 2;
    y <= #3 3;
    #2 $display("assign %0d", y);
    deassign y;
    #2 $display("deassign %0d", y);

    force z = 9;
    '{z, w} <= #1 p;
    #2 $display("pattern %0d %0d", z, w);
    {z, u} <= @(e) 64'h00000007_00000006;
    #1 -> e;
    #1 $display("concatenation %0d %0d", z, u);
    z <= #(d) 1;
    z <= 2;
    #1 $display("no delay %0d", z);
    release z;
    w = 0;
    '{z, w} <= #(d) p;
    z <= 3;
    #1 $display("no delay, released %0d %0d", z, w);

    // A static property is one variable, however it is named.
    force C::s = 9;
    {c.s, u} <= #1 64'h00000007_00000004;
    #2 $display("static %0d %0d", C::s, u);
    release C::s;
    C::s <= #1 5;
    #2 $display("static, released %0d", C::s);

    force v = 4'b1010;
    v[0] <= #1 1;
    v[2] <= @(e) 1;
    #2 -> e;
    #1 $display("bits %b", v);
    release v;
    v[0] <= #1 1;
    #2 $display("bits, released %b", v);

    // An update that is not performed is no event.
    force q = 0;
    r <= @(posedge q) 1;
    q <= #1 1;
    #2 $display("no edge %0d", r);
    release q;
    q <= #1 1;
    #2 $display("edge %0d", r);
  end
endmodule
