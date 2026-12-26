// An ordering in an inline constraint applies to that call only (18.5.9, 18.7).
module t;
  class C;
    rand bit s;
    rand bit [1:0] d;
    constraint c { s -> d == 0; }
  endclass

  C c;
  int plain, ordered;
  bit ok;

  // By the Hoeffding bound a count of 4000 calls is this far from its expected value with
  // probability below 5e-9.
  function automatic bit near(int n, int expected);
    return n > expected - 200 && n < expected + 200;
  endfunction

  // The two kinds of call alternate. s is 1 in 1/2 of the ordered calls and in 1/5 of the
  // others.
  initial begin
    c = new;
    ok = 1;
    repeat (4000) begin
      if ((c.randomize() with { solve s before d; }) != 1) ok = 0;
      if (c.s) ordered++;
      if (c.randomize() != 1) ok = 0;
      if (c.s) plain++;
    end
    if (!ok) $display("a call failed");
    if (near(ordered, 2000)) $display("inline: ok");
    else $display("inline: wrong");
    if (near(plain, 800)) $display("plain: ok");
    else $display("plain: wrong");
  end
endmodule
