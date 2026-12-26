// 18.4, 18.8, 8.12: 40 random variables in a base class and 40 in a derived one
// each have their own mode. A shallow copy takes over all of the modes, and
// rand_mode() on the object through a base class handle changes all of them. Each
// line lists the variables that kept their value in 20 calls, or those that
// changed when they are fewer. A correct simulator fails with probability below
// 1e-189.
class Base;
  rand int b0, b1, b2, b3, b4, b5, b6, b7, b8, b9;
  rand int b10, b11, b12, b13, b14, b15, b16, b17, b18, b19;
  rand int b20, b21, b22, b23, b24, b25, b26, b27, b28, b29;
  rand int b30, b31, b32, b33, b34, b35, b36, b37, b38, b39;
endclass

class Derived extends Base;
  rand int d0, d1, d2, d3, d4, d5, d6, d7, d8, d9;
  rand int d10, d11, d12, d13, d14, d15, d16, d17, d18, d19;
  rand int d20, d21, d22, d23, d24, d25, d26, d27, d28, d29;
  rand int d30, d31, d32, d33, d34, d35, d36, d37, d38, d39;

  function bit [79:0][31:0] values();
    return {d39, d38, d37, d36, d35, d34, d33, d32, d31, d30,
            d29, d28, d27, d26, d25, d24, d23, d22, d21, d20,
            d19, d18, d17, d16, d15, d14, d13, d12, d11, d10,
            d9, d8, d7, d6, d5, d4, d3, d2, d1, d0,
            b39, b38, b37, b36, b35, b34, b33, b32, b31, b30,
            b29, b28, b27, b26, b25, b24, b23, b22, b21, b20,
            b19, b18, b17, b16, b15, b14, b13, b12, b11, b10,
            b9, b8, b7, b6, b5, b4, b3, b2, b1, b0};
  endfunction
endclass

module top;
  Derived p = new;
  Derived q;
  Base h;

  function automatic string list(bit [79:0] set);
    string s;
    s = "";
    for (int i = 0; i < 40; i++)
      if (set[i]) s = {s, $sformatf(" b%0d", i)};
    for (int i = 0; i < 40; i++)
      if (set[40 + i]) s = {s, $sformatf(" d%0d", i)};
    return s;
  endfunction

  task phase(string tag, Derived o);
    bit [79:0][31:0] old_values, new_values;
    bit [79:0] changed;
    int ok;
    ok = 0;
    changed = 0;
    repeat (20) begin
      old_values = o.values();
      ok += o.randomize();
      new_values = o.values();
      for (int i = 0; i < 80; i++)
        if (new_values[i] != old_values[i]) changed[i] = 1;
    end
    if ($countones(changed) > 40)
      $display("%s: ok=%0d kept:%s", tag, ok, list(~changed));
    else
      $display("%s: ok=%0d changed:%s", tag, ok, list(changed));
  endtask

  initial begin
    h = p;
    p.b5.rand_mode(0);
    p.d0.rand_mode(0);
    p.d24.rand_mode(0);
    p.d30.rand_mode(0);
    phase("four off", p);
    q = new p;
    h.rand_mode(1);
    phase("copy", q);
    phase("original on", p);
    h.rand_mode(0);
    h.b5.rand_mode(1);
    phase("only b5 on", p);
  end
endmodule
