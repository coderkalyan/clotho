// std::randomize() with takes orderings, weights and soft constraints like the method of a class
// (18.12, 18.12.1, 18.5.3, 18.5.9, 18.5.13).
module t;
  bit s;
  bit [1:0] d, x, y;
  int s_count, x_count;
  bit failed, other_y;

  // By the Hoeffding bound a count of 4000 calls is this far from its expected value with
  // probability below 5e-9.
  function automatic bit near(int n, int expected);
    return n > expected - 200 && n < expected + 200;
  endfunction

  initial begin
    repeat (4000) begin
      if ((std::randomize(s, d) with { s -> d == 0; solve s before d; }) != 1) failed = 1;
      if (s) s_count++;
      if ((std::randomize(x) with { x dist {0 := 1, 1 := 3}; }) != 1) failed = 1;
      if (x == 1) x_count++;
      if ((std::randomize(y) with { soft y == 1; soft y == 2; }) != 1) failed = 1;
      if (y != 2) other_y = 1;
    end
    if (failed) $display("a call failed");
    if (near(s_count, 2000)) $display("order: ok");
    else $display("order: wrong");
    if (near(x_count, 3000)) $display("weights: ok");
    else $display("weights: wrong");
    if (other_y) $display("soft: wrong");
    else $display("soft: ok");
  end
endmodule
