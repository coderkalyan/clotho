// At size 1 the elements leave only ack=0. The call uses that value and does not fail, the sizes
// stay equally likely, and the weights at the other sizes are not changed to compensate
// (18.5.3, 18.5.7.1).
module t;
  class C;
    rand bit pay[];
    rand bit ack;
    constraint k {
      pay.size() inside {[1:3]};
      ack dist {0 := 1, 1 := 1};
      foreach (pay[i]) pay[i] == 0;
      foreach (pay[i]) if (pay.size() == 1) pay[i] == ack;
    }
  endclass

  C c;
  int fails;
  int count[4][2];  // by size and ack
  bit illegal;

  // By the Hoeffding bound a count of 6000 calls is this far from its expected value with
  // probability below 5e-9.
  function automatic bit near(int n, int expected);
    return n > expected - 250 && n < expected + 250;
  endfunction

  // If ack were kept from the choice of the size, about 1000 calls would fail. If all results
  // together had to meet the weights, ack would be 1 about 1500 times at each of sizes 2 and 3.
  initial begin
    c = new;
    repeat (6000) begin
      if (c.randomize() != 1) fails++;
      else if (c.pay.size() < 1 || c.pay.size() > 3) illegal = 1;
      else begin
        count[c.pay.size()][c.ack]++;
        foreach (c.pay[i]) if (c.pay[i] != 0) illegal = 1;
      end
    end
    if (count[1][1] != 0) illegal = 1;
    if (illegal) $display("a call broke a constraint");
    $display("failures: %0d", fails);

    for (int s = 1; s <= 3; s++) begin
      if (near(count[s][0] + count[s][1], 2000)) $display("size %0d: ok", s);
      else $display("size %0d: %0d calls, not about 2000", s, count[s][0] + count[s][1]);
    end
    for (int s = 2; s <= 3; s++) begin
      if (near(count[s][0], 1000) && near(count[s][1], 1000)) $display("ack at size %0d: ok", s);
      else $display("ack at size %0d: %0d %0d, not about 1000 each", s, count[s][0], count[s][1]);
    end
  end
endmodule
