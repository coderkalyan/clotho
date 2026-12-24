// 18.3, 18.4: a rand variable can take any value of its declared range, with
// its declared sign and width, and no value outside it.
class C;
  rand bit [7:0] u;
  rand byte s;
  rand bit [99:0] w;
endclass

module top;
  C p = new;
  int ok;

  initial begin
    ok = p.randomize() with { u == 0; s == -128; w == 0; };
    $display("low ok=%0d u=%0d s=%0d w=%h", ok, p.u, p.s, p.w);
    ok = p.randomize() with { u == 255; s == 127; w == '1; };
    $display("high ok=%0d u=%0d s=%0d w=%h", ok, p.u, p.s, p.w);
    ok = p.randomize() with { u > 255; };
    $display("u above ok=%0d", ok);
    ok = p.randomize() with { s < -128; };
    $display("s below ok=%0d", ok);
  end
endmodule
