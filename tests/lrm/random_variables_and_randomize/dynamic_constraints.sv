// 18.10: dist weights that are state variables take the values they have at each
// call. A total weight of zero excludes a value (18.5.3).
class C;
  int w1, w2;
  rand int y;
  constraint dy { y dist { 1 := w1, 2 := w2 }; }
endclass

module top;
  C p = new;
  int ok;

  initial begin
    p.w1 = 0;
    p.w2 = 1;
    ok = p.randomize();
    $display("weights 0 1: ok=%0d y=%0d", ok, p.y);
    p.w1 = 3;
    p.w2 = 0;
    ok = p.randomize();
    $display("weights 3 0: ok=%0d y=%0d", ok, p.y);
  end
endmodule
