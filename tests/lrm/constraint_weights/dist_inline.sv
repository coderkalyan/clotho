// A dist in an inline constraint applies to that call only, and its weights can be variables of
// the caller (18.5.3, 18.7).
module t;
  class C;
    rand bit [1:0] x;
  endclass

  C c;

  // By the Hoeffding bound a count of 4000 calls is this far from its expected value with
  // probability below 5e-9.
  function automatic bit near(int n, int expected);
    return n > expected - 200 && n < expected + 200;
  endfunction

  function automatic void check(C h, int v, int w);
    int inline_count[4], plain_count[4];
    bit failed, plain_ok = 1;
    repeat (4000) begin
      if ((h.randomize() with { x dist {0 := v, 1 := w}; }) != 1) failed = 1;
      inline_count[h.x]++;
      if (h.randomize() != 1) failed = 1;
      plain_count[h.x]++;
    end
    if (failed) $display("a call failed");
    if (near(inline_count[0], 1000) && near(inline_count[1], 3000)) $display("inline: ok");
    else $display("inline: wrong");
    foreach (plain_count[i]) if (!near(plain_count[i], 1000)) plain_ok = 0;
    if (plain_ok) $display("plain: ok");
    else $display("plain: wrong");
  endfunction

  initial begin
    c = new;
    check(c, 1, 3);
  end
endmodule
