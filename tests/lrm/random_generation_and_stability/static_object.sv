// 18.14.1: an object created by a static initializer is seeded with the next
// value of the initialization RNG of the instance: the same for the only object
// of two instances, different for two objects of one instance. This includes an
// object that the constructor of such an object creates.
package pkg;
  typedef bit [3:0][31:0] seq_t;

  class R;
    rand int x;
    function seq_t draw();
      seq_t s;
      for (int i = 0; i < 4; i++) begin
        void'(this.randomize());
        s[i] = x;
      end
      return s;
    endfunction
  endclass

  class Outer;
    R inner;
    function new();
      inner = new;
    endfunction
  endclass
endpackage

module one;
  pkg::R o = new;
endmodule

module two;
  pkg::R o1 = new;
  pkg::R o2 = new;
endmodule

module nested;
  pkg::Outer o = new;
endmodule

module top;
  one    u1();
  one    u2();
  two    u3();
  nested u4();
  nested u5();
  pkg::seq_t a, b;

  initial begin
    a = u1.o.draw();
    void'($urandom);
    b = u2.o.draw();
    $display("two instances agree: %b", a == b);
    a = u3.o1.draw();
    b = u3.o2.draw();
    $display("objects of one instance differ: %b", a != b);
    a = u4.o.inner.draw();
    b = u5.o.inner.draw();
    $display("nested objects of two instances agree: %b", a == b);
  end
endmodule
