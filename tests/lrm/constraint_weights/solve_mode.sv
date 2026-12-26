// An ordering has no effect while its block is disabled (18.5.9, 18.9; request: ruling on
// orderings that count).
module t;
  class C;
    rand bit s;
    rand bit [1:0] d;
    constraint c { s -> d == 0; }
    constraint order { solve s before d; }
  endclass

  C c;

  // By the Hoeffding bound a count of 4000 calls is this far from its expected value with
  // probability below 5e-9.
  function automatic bit near(int n, int expected);
    return n > expected - 200 && n < expected + 200;
  endfunction

  function automatic void check(string name, C h, int expected);
    int count;
    bit ok = 1;
    repeat (4000) begin
      if (h.randomize() != 1) ok = 0;
      if (h.s) count++;
    end
    if (ok && near(count, expected)) $display("%s: ok", name);
    else $display("%s: wrong", name);
  endfunction

  initial begin
    c = new;
    check("enabled", c, 2000);
    c.order.constraint_mode(0);
    check("disabled", c, 800);
    c.order.constraint_mode(1);
    check("enabled again", c, 2000);
  end
endmodule
