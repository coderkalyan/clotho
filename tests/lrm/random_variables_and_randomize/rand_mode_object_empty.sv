// 18.8, 18.11.1: without a variable name, rand_mode() acts on all random
// variables of the object. When there are none it is legal and changes nothing:
// turning them on does not make x random.
class C;
  int x = 5;
endclass

module top;
  C p = new;
  int ok;

  initial begin
    p.rand_mode(0);
    ok = p.randomize();
    $display("off: ok=%0d x=%0d", ok, p.x);
    p.rand_mode(1);
    ok = p.randomize();
    $display("on: ok=%0d x=%0d", ok, p.x);
  end
endmodule
