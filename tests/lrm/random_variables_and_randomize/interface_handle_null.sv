// 18.4: a null rand handle of an interface class type contains nothing to
// randomize. The call succeeds, the other variables are randomized and the handle
// stays null. A correct simulator fails with probability 2**-640.
interface class Drawn;
endclass

class Holder;
  rand Drawn h;
  rand int x;
endclass

module top;
  Holder p = new;
  int ok, old;
  bit changed;

  initial begin
    repeat (20) begin
      old = p.x;
      ok += p.randomize();
      if (p.x != old) changed = 1;
    end
    $display("ok=%0d x changed=%0d still null=%0d", ok, changed, p.h == null);
  end
endmodule
