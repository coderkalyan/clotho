// $ is the highest value of the type that the expression has by itself, also if the items widen it.
// It is 3 for the sum of two 2-bit variables, and 7 if one of them is extended to 3 bits. That
// determines the values of the range and its weight (18.5.3, 11.4.13).
module t;
  class Empty;
    rand bit [1:0] a, b;
    constraint c { a + b dist {0 := 1, [4:$] := 9}; }
  endclass

  class Two;
    rand bit [1:0] a, b;
    constraint c { a + b dist {0 := 2, [2:$] := 1}; }
  endclass

  class Four;
    rand bit [1:0] a, b;
    constraint c { a + {1'b0, b} dist {0 := 4, [4:$] := 1}; }
  endclass

  Empty e;
  Two t2;
  Four f;
  int e_count[7], t_count[7], f_count[7];
  bit failed;

  // By the Hoeffding bound a count of 4000 calls is this far from its expected value with
  // probability below 5e-9.
  function automatic bit near(int n, int expected);
    return n > expected - 200 && n < expected + 200;
  endfunction

  initial begin
    e = new;
    t2 = new;
    f = new;
    repeat (4000) begin
      if (e.randomize() != 1) failed = 1;
      e_count[int'(e.a) + int'(e.b)]++;
      if (t2.randomize() != 1) failed = 1;
      t_count[int'(t2.a) + int'(t2.b)]++;
      if (f.randomize() != 1) failed = 1;
      f_count[int'(f.a) + int'(f.b)]++;
    end
    if (failed) $display("a call failed");
    if (e_count[0] == 4000) $display("[4:3]: ok");
    else $display("[4:3]: wrong");
    if (near(t_count[0], 2000) && t_count[0] + t_count[2] + t_count[3] == 4000)
      $display("[2:3]: ok");
    else $display("[2:3]: wrong");
    if (near(f_count[0], 2000) && f_count[0] + f_count[4] + f_count[5] + f_count[6] == 4000)
      $display("[4:7]: ok");
    else $display("[4:7]: wrong");
  end
endmodule
