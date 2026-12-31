// The size of a range counts all values between its bounds, also those that the expression can
// never have: [14:17] has 4 values for a 4-bit variable, and [-2:2] has 5 for a size (18.5.3).
module t;
  class C;
    rand bit [3:0] x;
    rand bit a[];
    constraint c {
      x dist {[14:17] := 1, 3 := 1};
      a.size() dist {[-2:2] := 1, 3 := 1};
    }
  endclass

  C c;
  int x_count[16], a_count[4];
  bit failed;

  // By the Hoeffding bound a count of 4000 calls is this far from its expected value with
  // probability below 5e-9.
  function automatic bit near(int n, int expected);
    return n > expected - 200 && n < expected + 200;
  endfunction

  // If only possible values counted, x would be 3 in 1/3 of the calls and the size in 1/4.
  initial begin
    c = new;
    repeat (4000) begin
      if (c.randomize() != 1) failed = 1;
      x_count[c.x]++;
      if (c.a.size() < 4) a_count[c.a.size()]++;
    end
    if (failed) $display("a call failed");
    if (near(x_count[3], 800) && near(x_count[14], 1600) && near(x_count[15], 1600)
        && x_count[3] + x_count[14] + x_count[15] == 4000) $display("variable: ok");
    else $display("variable: wrong");
    if (near(a_count[0], 1111) && near(a_count[1], 1111) && near(a_count[2], 1111)
        && near(a_count[3], 667)
        && a_count[0] + a_count[1] + a_count[2] + a_count[3] == 4000) $display("size: ok");
    else $display("size: wrong");
  end
endmodule
