// 18.7.1: in obj.randomize() with, local::obj is the object being randomized,
// so local::obj.x is its random variable and not the value before the call.
class C;
  rand int x;
endclass

module top;
  C obj = new;
  int ok;

  initial begin
    obj.x = 3;
    ok = obj.randomize() with { local::obj.x == 7; };
    $display("ok=%0d x=%0d", ok, obj.x);
  end
endmodule
