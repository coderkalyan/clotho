// constraint_mode() without a constraint name applies to all constraints of the object. For
// a static one that changes the other objects too, for the rest it does not (18.9, 18.5.10).
module t;
  class C;
    rand bit [7:0] x, y;
    static constraint shared { x == 100; }
    constraint own { y == 200; }
  endclass

  C a, b;

  initial begin
    a = new;
    b = new;
    a.constraint_mode(0);
    $display("a: shared %0d own %0d", a.shared.constraint_mode(), a.own.constraint_mode());
    $display("b: shared %0d own %0d", b.shared.constraint_mode(), b.own.constraint_mode());
  end
endmodule
