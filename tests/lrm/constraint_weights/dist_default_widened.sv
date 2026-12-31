// default covers the values of the type that the expression has by itself. The item 0 widens the sum
// of two 2-bit variables, so it can be up to 6, but default only covers 1 to 3 (18.5.3).
module t;
  class C;
    rand bit [1:0] a, b;
    constraint c { a + b dist {0 := 1, default :/ 1}; }
  endclass

  C c;
  int count[7];
  bit failed;

  // By the Hoeffding bound a count of 4000 calls is this far from its expected value with
  // probability below 5e-9.
  function automatic bit near(int n, int expected);
    return n > expected - 200 && n < expected + 200;
  endfunction

  initial begin
    c = new;
    repeat (4000) begin
      if (c.randomize() != 1) failed = 1;
      count[int'(c.a) + int'(c.b)]++;
    end
    if (failed) $display("a call failed");
    if (near(count[0], 2000)) $display("weights: ok");
    else $display("weights: wrong");
    $write("sums:");
    foreach (count[i]) if (count[i] != 0) $write(" %0d", i);
    $write("\n");
  end
endmodule
