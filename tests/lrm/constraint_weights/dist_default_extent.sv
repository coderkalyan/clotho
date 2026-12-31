// default contains no values if the other items list all values, and its weight then does not
// matter. It contains all values if it is the only item (18.5.3).
module t;
  class C;
    rand bit a;
    rand bit [1:0] b;
    constraint c {
      a dist {0 := 1, 1 := 3, default :/ 4};
      b dist {default :/ 5};
    }
  endclass

  C c;
  int a_count[2], b_count[4];
  bit failed, b_ok;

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
    b_ok = 1;
    foreach (b_count[i]) if (!near(b_count[i], 1000)) b_ok = 0;
    if (near(a_count[0], 1000) && near(a_count[1], 3000)) $display("no values: ok");
    else $display("no values: wrong");
    if (b_ok) $display("all values: ok");
    else $display("all values: wrong");
  end
endmodule
