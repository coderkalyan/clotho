interface class I;
endclass

class Base;
  int id;
endclass

class D extends Base implements I;
endclass

class E extends Base implements I;
endclass

module top;
  D d;
  E e;
  Base b;
  I i;
  int ok;
  initial begin
    d = new;
    d.id = 5;
    i = d;
    ok = $cast(b, i);
    $display("Base: %0d", ok);
    $display("id=%0d", b.id);
    ok = $cast(e, i);
    $display("E: %0d", ok);
  end
endmodule
