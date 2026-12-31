// An item can have more than 64 bits. The low 64 bits of 2**80 are 0 (18.5.3).
module t;
  class C;
    rand bit [99:0] x;
    constraint c { x dist {(100'h1 << 80) := 1, 3 := 1}; }
  endclass

  C c;
  int wide_count, three_count;
  bit ok;

  // By the Hoeffding bound a count of 4000 calls is this far from its expected value with
  // probability below 5e-9.
  function automatic bit near(int n, int expected);
    return n > expected - 200 && n < expected + 200;
  endfunction

  initial begin
    c = new;
    ok = 1;
    repeat (4000) begin
      if (c.randomize() != 1) ok = 0;
      if (c.x == (100'h1 << 80)) wide_count++;
      else if (c.x == 3) three_count++;
      else ok = 0;
    end
    if (!near(wide_count, 2000) || !near(three_count, 2000)) ok = 0;
    if (ok) $display("weights: ok");
    else $display("weights: wrong");
  end
endmodule
