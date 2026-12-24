// 18.11: only the argument is random for the call, in an object without any
// constraint. The line tells which variables changed in 20 calls. A correct
// simulator fails with probability 2**-640.
class Child;
  rand int v;
endclass

class Base;
  rand int b;
endclass

class Derived extends Base;
  rand int d;
  int plain;
  rand Child c = new;
endclass

module top;
  Derived p = new;
  int ok, old_b, old_d, old_plain, old_v;
  bit changed_b, changed_d, changed_plain, changed_v;

  initial begin
    repeat (20) begin
      old_b = p.b;
      old_d = p.d;
      old_plain = p.plain;
      old_v = p.c.v;
      ok += p.randomize(b);
      if (p.b != old_b) changed_b = 1;
      if (p.d != old_d) changed_d = 1;
      if (p.plain != old_plain) changed_plain = 1;
      if (p.c.v != old_v) changed_v = 1;
    end
    $display("ok=%0d b=%0d d=%0d plain=%0d c.v=%0d", ok, changed_b, changed_d,
             changed_plain, changed_v);
  end
endmodule
