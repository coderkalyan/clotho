// An argument of randomize() may name an inherited property that is not declared
// rand; it is then random for that call (18.11).
class Base;
  int plain;
  rand int held;
endclass

class Derived extends Base;
endclass

module top;
  Derived p = new;
  int ok, old_plain, old_held;
  bit changed_plain, changed_held, in_range = 1;

  initial begin
    repeat (20) begin
      old_plain = p.plain;
      old_held = p.held;
      ok += p.randomize(plain) with { plain inside {[100:199]}; };
      if (p.plain != old_plain) changed_plain = 1;
      if (p.held != old_held) changed_held = 1;
      if (!(p.plain inside {[100:199]})) in_range = 0;
    end
    $display("ok=%0d plain=%0d held=%0d range=%0d", ok, changed_plain, changed_held, in_range);
  end
endmodule
