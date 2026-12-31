// ack=1 goes with size 2, for which the elements have no solution. The size is chosen before the
// foreach constraint is solved, so half of the calls choose size 2 and fail, and size 3 is not
// tried instead (18.5.3, 18.5.7.1). A call that fails changes nothing and does not call
// post_randomize() (18.6.3).
module t;
  class C;
    rand bit pay[];
    rand bit ack;
    int post_calls;
    constraint k {
      ack dist {0 := 1, 1 := 1};
      if (ack) pay.size() == 2; else pay.size() == 3;
      foreach (pay[i]) pay[i] == 0;
      ack -> pay[0] == 1;
    }
    function void post_randomize();
      post_calls++;
    endfunction
  endclass

  C c;
  int fails, successes, wrong_results, changes;

  // By the Hoeffding bound a count of 4000 calls is this far from its expected value with
  // probability below 5e-9.
  function automatic bit near(int n, int expected);
    return n > expected - 200 && n < expected + 200;
  endfunction

  // Before each call the variables get values that no successful call can give.
  initial begin
    c = new;
    repeat (4000) begin
      c.ack = 1;
      c.pay = new[5];
      foreach (c.pay[i]) c.pay[i] = 1;
      if (c.randomize() == 1) begin
        successes++;
        if (c.ack != 0 || c.pay.size() != 3) wrong_results++;
        else foreach (c.pay[i]) if (c.pay[i] != 0) wrong_results++;
      end
      else begin
        fails++;
        if (c.ack != 1 || c.pay.size() != 5) changes++;
        else foreach (c.pay[i]) if (c.pay[i] != 1) changes++;
      end
    end
    if (near(fails, 2000)) $display("failures: ok");
    else $display("failures: %0d, not about 2000", fails);
    $display("wrong results of successful calls: %0d", wrong_results);
    $display("changes by failed calls: %0d", changes);
    if (c.post_calls == successes) $display("post_randomize: ok");
    else $display("post_randomize: %0d calls for %0d successes", c.post_calls, successes);
  end
endmodule
