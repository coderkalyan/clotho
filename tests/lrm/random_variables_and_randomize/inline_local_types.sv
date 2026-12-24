// 18.7.1: local:: may qualify a class scope and a type name, which are then not
// the ones declared in the class of the object.
class Cfg;
  static int lim = 9;
endclass

class C;
  class Cfg;
    static int lim = 5;
  endclass
  typedef bit [1:0] word_t;
  rand int x, y;
endclass

module top;
  typedef bit [7:0] word_t;
  C p = new;
  int n = 305;
  int ok;

  initial begin
    ok = p.randomize() with { x == local::Cfg::lim; y == local::word_t'(n); };
    $display("ok=%0d x=%0d y=%0d", ok, p.x, p.y);
  end
endmodule
