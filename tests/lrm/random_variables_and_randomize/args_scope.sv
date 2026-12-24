// 18.11: the scope of the arguments is the object's class, so a variable of the
// same name at the call is not meant and does not change.
class C;
  bit [7:0] x;
endclass

module top;
  C p = new;
  bit [7:0] x = 200;
  int ok;

  initial begin
    ok = p.randomize(x) with { x == 5; };
    $display("ok=%0d p.x=%0d x=%0d", ok, p.x, x);
  end
endmodule
