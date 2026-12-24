// 18.11.1: randomize(null) treats every member as state and changes nothing. It
// is a call of randomize(), so the hooks of the object run (18.6.2). Later calls
// randomize again: x changes in 20 of them, except with probability 2**-640.
class C;
  rand int x, y;
  int pre, post;
  function void pre_randomize();
    pre++;
  endfunction
  function void post_randomize();
    post++;
  endfunction
endclass

module top;
  C p = new;
  int ok, old;
  bit changed;

  initial begin
    p.x = 3;
    p.y = 9;
    ok = p.randomize(null);
    $display("null: ok=%0d x=%0d y=%0d", ok, p.x, p.y);
    $display("hooks: pre=%0d post=%0d", p.pre, p.post);
    ok = 0;
    repeat (20) begin
      old = p.x;
      ok += p.randomize();
      if (p.x != old) changed = 1;
    end
    $display("random again: ok=%0d changed=%0d", ok, changed);
  end
endmodule
