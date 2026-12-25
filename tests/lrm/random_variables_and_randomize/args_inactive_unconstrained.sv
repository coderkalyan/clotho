// 18.11: an argument that rand_mode() made inactive is random for the call, in
// an object without constraints. The modes are as before once the call returns,
// so a plain call leaves the variable alone. A correct simulator fails with
// probability 2 * 2**-640.
class C;
  rand int x, y;
  int z;
endclass

module top;
  C p = new;
  int ok, old, saved;
  bit changed, moved;

  initial begin
    p.x.rand_mode(0);
    p.y = 50;
    p.z = 60;
    repeat (20) begin
      old = p.x;
      ok += p.randomize(x);
      if (p.x != old) changed = 1;
    end
    $display("(x): ok=%0d x changed=%0d y=%0d z=%0d", ok, changed, p.y, p.z);
    $display("modes: x=%0d y=%0d", p.x.rand_mode(), p.y.rand_mode());

    ok = 0;
    changed = 0;
    saved = p.x;
    repeat (20) begin
      old = p.y;
      ok += p.randomize();
      if (p.y != old) changed = 1;
      if (p.x != saved) moved = 1;
    end
    $display("(): ok=%0d x changed=%0d y changed=%0d z=%0d", ok, moved, changed, p.z);
  end
endmodule
