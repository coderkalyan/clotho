// A range keeps its whole weight if another constraint excludes some of its values: the one
// value left in [0:2] is 3 times as probable as the value 3 (18.5.3, the example with x > 101).
module t;
  class C;
    rand bit [1:0] a, b;
    constraint c {
      a > 1;
      a dist {[0:2] := 1, 3 := 1};
      b > 1;
      b dist {[0:2] :/ 3, 3 := 1};
    }
  endclass

  C c;
  int a_count[4], b_count[4];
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
    if (near(a_count[2], 3000) && near(a_count[3], 1000) && a_count[0] == 0 && a_count[1] == 0)
      $display(":= ok");
    else $display(":= wrong");
    if (near(b_count[2], 3000) && near(b_count[3], 1000) && b_count[0] == 0 && b_count[1] == 0)
      $display(":/ ok");
    else $display(":/ wrong");
  end
endmodule
