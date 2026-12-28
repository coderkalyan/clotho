// 18.4: the elements of an array declared randc are treated as randc, and an
// object handle shall not be declared randc.
module top;
  class Leaf;
    rand int v;
  endclass

  class C;
    randc Leaf h[];
  endclass

  C p = new;
  int ok;

  initial begin
    p.h = new[1];
    p.h[0] = new;
    ok = p.randomize();
    $display("ok=%0d", ok);
  end
endmodule
