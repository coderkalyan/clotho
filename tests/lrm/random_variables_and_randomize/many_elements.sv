// 18.4, 18.8: each of the 70 elements of an array has its own mode, and without
// an index rand_mode() acts on all of them. Each line lists the elements that
// kept their value in 20 calls, or those that changed when they are fewer. A
// correct simulator fails with probability below 1e-189.
class C;
  rand int a [70];
endclass

module top;
  C p = new;

  function automatic string list(bit [69:0] set);
    string s;
    s = "";
    for (int i = 0; i < 70; i++)
      if (set[i]) s = {s, $sformatf(" %0d", i)};
    return s;
  endfunction

  task phase(string tag);
    int old [70];
    bit [69:0] changed;
    int ok;
    ok = 0;
    changed = 0;
    repeat (20) begin
      old = p.a;
      ok += p.randomize();
      for (int i = 0; i < 70; i++)
        if (p.a[i] != old[i]) changed[i] = 1;
    end
    if ($countones(changed) > 35)
      $display("%s: ok=%0d kept:%s", tag, ok, list(~changed));
    else
      $display("%s: ok=%0d changed:%s", tag, ok, list(changed));
  endtask

  initial begin
    p.a[1].rand_mode(0);
    p.a[69].rand_mode(0);
    phase("two off");
    p.a.rand_mode(0);
    phase("array off");
    p.a[64].rand_mode(1);
    phase("only 64 on");
    p.a.rand_mode(1);
    phase("array on");
  end
endmodule
