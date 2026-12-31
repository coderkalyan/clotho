// An item is not truncated to the width of the expression: 17 is not a value of 4 bits, so it
// matches nothing, and [14:17] matches 14 and 15 (18.5.3).
module t;
  class C;
    rand bit [3:0] a, b;
    constraint c {
      a dist {17 := 1, 2 := 1};
      b dist {[14:17] :/ 1, 0 := 1};
    }
  endclass

  C c;
  int a_count[16], b_count[16];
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
      a_count[c.a]++;
      b_count[c.b]++;
    end
    if (failed) $display("a call failed");
    if (a_count[2] == 4000) $display("value: ok");
    else $display("value: wrong");
    if (near(b_count[14], 1000) && near(b_count[15], 1000) && near(b_count[0], 2000)
        && b_count[0] + b_count[14] + b_count[15] == 4000) $display("range: ok");
    else $display("range: wrong");
  end
endmodule
