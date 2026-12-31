// := gives its weight to each value of a range, :/ to the range as a whole (18.5.3).
module t;
  class C;
    rand bit [1:0] a, b;
    constraint c {
      a dist {[0:2] := 2, 3 := 2};
      b dist {[0:2] :/ 2, 3 :/ 2};
    }
  endclass

  C c;
  int a_count[4], b_count[4];
  bit failed, a_ok, b_ok;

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
    a_ok = 1;
    b_ok = 1;
    foreach (a_count[i]) if (!near(a_count[i], 1000)) a_ok = 0;
    foreach (b_count[i]) if (!near(b_count[i], i == 3 ? 2000 : 667)) b_ok = 0;
    if (a_ok) $display("each value: ok");
    else $display("each value: wrong");
    if (b_ok) $display("whole range: ok");
    else $display("whole range: wrong");
  end
endmodule
