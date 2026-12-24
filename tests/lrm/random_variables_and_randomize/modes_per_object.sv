// 18.8: the mode of a nonstatic variable belongs to one object. Other objects,
// existing or new, are not affected.
class C;
  rand int x;
endclass

module top;
  C a = new;
  C b = new;
  C late;

  initial begin
    a.x.rand_mode(0);
    late = new;
    $display("a=%0d", a.x.rand_mode());
    $display("b=%0d", b.x.rand_mode());
    $display("late=%0d", late.x.rand_mode());
  end
endmodule
