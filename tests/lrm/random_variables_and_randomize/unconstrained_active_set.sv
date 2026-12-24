// 18.6.1, 18.8, 18.11.1: which variables a call randomizes, in an object without
// any constraint. Each line tells which ones changed in 20 calls. A correct
// simulator fails with probability below 1e-100.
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
  typedef enum {BASE_HANDLE, ALL, NONE} call_e;

  Derived p = new;
  Base h;

  task phase(string tag, call_e how);
    int ok, old_b, old_d, old_plain, old_v;
    bit changed_b, changed_d, changed_plain, changed_v;
    ok = 0;
    changed_b = 0;
    changed_d = 0;
    changed_plain = 0;
    changed_v = 0;
    repeat (20) begin
      old_b = p.b;
      old_d = p.d;
      old_plain = p.plain;
      old_v = p.c.v;
      case (how)
        BASE_HANDLE: ok += h.randomize();
        ALL: ok += p.randomize();
        NONE: ok += p.randomize(null);
      endcase
      if (p.b != old_b) changed_b = 1;
      if (p.d != old_d) changed_d = 1;
      if (p.plain != old_plain) changed_plain = 1;
      if (p.c.v != old_v) changed_v = 1;
    end
    $display("%s: ok=%0d b=%0d d=%0d plain=%0d c.v=%0d", tag, ok, changed_b,
             changed_d, changed_plain, changed_v);
  endtask

  initial begin
    h = p;
    phase("base handle", BASE_HANDLE);
    p.b.rand_mode(0);
    phase("b off", ALL);
    p.rand_mode(0);
    phase("object off", ALL);
    p.rand_mode(1);
    phase("object on", ALL);
    phase("randomize(null)", NONE);
  end
endmodule
