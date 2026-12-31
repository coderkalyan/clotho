// A weight is evaluated in its own width, and the result is interpreted as unsigned in that
// width: 200 + 100 is 44 in 8 bits, and -1 is 3 in 2 bits (18.5.3).
module t;
  class C;
    rand bit a, b;
    bit [7:0] v = 200, w = 100;
    bit signed [1:0] m = -1;
    constraint c {
      a dist {0 := v + w, 1 := 44};
      b dist {0 := m, 1 := 1};
    }
  endclass

  C c;
  int a_count[2], b_count[2];
  bit failed;

  // By the Hoeffding bound a count of 4000 calls is this far from its expected value with
  // probability below 5e-9.
  function automatic bit near(int n, int expected);
    return n > expected - 200 && n < expected + 200;
  endfunction

  // With 300 for the sum, a would be 1 in 512 calls. With 2**32-1 for -1, b would never be 1.
  initial begin
    c = new;
    repeat (4000) begin
      if (c.randomize() != 1) failed = 1;
      a_count[c.a]++;
      b_count[c.b]++;
    end
    if (failed) $display("a call failed");
    if (near(a_count[0], 2000) && near(a_count[1], 2000)) $display("sum: ok");
    else $display("sum: wrong");
    if (near(b_count[0], 3000) && near(b_count[1], 1000)) $display("negative: ok");
    else $display("negative: wrong");
  end
endmodule
