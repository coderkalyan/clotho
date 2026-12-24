// 18.9: the mode of a constraint belongs to one object. Other objects, existing
// or new, are not affected.
class C;
  rand bit [7:0] x;
  constraint k { x < 10; }
endclass

module top;
  C a = new;
  C b = new;
  C late;
  int ok;

  initial begin
    a.k.constraint_mode(0);
    late = new;
    $display("modes a=%0d b=%0d late=%0d", a.k.constraint_mode(),
             b.k.constraint_mode(), late.k.constraint_mode());
    ok = a.randomize() with { x == 99; };
    $display("a against k ok=%0d", ok);
    ok = b.randomize() with { x == 99; };
    $display("b against k ok=%0d", ok);
  end
endmodule
