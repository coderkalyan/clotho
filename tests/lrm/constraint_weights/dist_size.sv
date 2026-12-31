// The expression can be the size of a rand dynamic array or queue. The number of values that the
// elements can have does not change the weights of the sizes (18.5.3, 18.4, 18.5.7.1).
module t;
  class C;
    rand bit [7:0] a[];
    rand bit [7:0] q[$];
    constraint c {
      a.size() dist {1 := 3, [2:3] :/ 1};
      q.size() dist {1 := 3, [2:3] :/ 1};
    }
  endclass

  C c;
  int a_count[4], q_count[4];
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
      if (c.a.size() < 4) a_count[c.a.size()]++;
      if (c.q.size() < 4) q_count[c.q.size()]++;
    end
    if (failed) $display("a call failed");
    if (near(a_count[1], 3000) && near(a_count[2], 500) && near(a_count[3], 500)
        && a_count[1] + a_count[2] + a_count[3] == 4000) $display("array: ok");
    else $display("array: wrong");
    if (near(q_count[1], 3000) && near(q_count[2], 500) && near(q_count[3], 500)
        && q_count[1] + q_count[2] + q_count[3] == 4000) $display("queue: ok");
    else $display("queue: wrong");
  end
endmodule
