// The size of a range is taken from its bounds in their common type, whatever type the expression has.
// A match compares the expression with each bound by itself (18.5.3, 11.4.13, 11.8.1, 11.8.2).
module t;
  // An unsigned bound makes the common type unsigned, so 8'shFB is zero-extended to 251 and the size
  // is 50. x >= 8'shFB is signed and x <= 32'd300 is unsigned, so 0 to 300 match.
  class Short;
    rand shortint x;
    constraint c { x dist {[8'shFB:32'd300] := 1, 1000 := 50}; }
  endclass

  class Long;
    rand longint x;
    constraint c { x dist {[8'shFB:32'd300] := 1, 1000 := 50}; }
  endclass

  // In 32 unsigned bits -5 is above 10, so the range is empty.
  class Empty;
    rand bit signed [7:0] x;
    constraint c { x dist {[-5:8'd10] := 1, 20 := 1}; }
  endclass

  // x is compared with 8'd5 as unsigned, and $ is the highest value in that order, 255. The range has
  // 251 values: 5 to 127 and all negative ones.
  class High;
    rand bit signed [7:0] x;
    constraint c { x dist {[8'd5:$] := 1, 1 := 251}; }
  endclass

  Short s;
  Long l;
  Empty e;
  High h;
  int s_lower, s_upper, s_single;
  int l_lower, l_upper, l_single;
  int e_single;
  int h_negative, h_positive, h_single;
  bit failed;

  // By the Hoeffding bound a count of 4000 calls is this far from its expected value with
  // probability below 5e-9.
  function automatic bit near(int n, int expected);
    return n > expected - 200 && n < expected + 200;
  endfunction

  // Checks the two parts of the range and the single item. No other value may occur.
  function automatic void check(string name, int part1, int n1, int part2, int n2, int single);
    if (near(part1, n1) && near(part2, n2) && near(single, 2000)
        && part1 + part2 + single == 4000) $display("%s: ok", name);
    else $display("%s: wrong", name);
  endfunction

  // 0 to 150 are 151 of the 301 values that match in Short and Long. With a size of 301 or 306, the
  // single item would be expected 570 or 562 times.
  initial begin
    s = new;
    l = new;
    e = new;
    h = new;
    repeat (4000) begin
      if (s.randomize() != 1) failed = 1;
      if (s.x >= 0 && s.x <= 150) s_lower++;
      if (s.x > 150 && s.x <= 300) s_upper++;
      if (s.x == 1000) s_single++;
      if (l.randomize() != 1) failed = 1;
      if (l.x >= 0 && l.x <= 150) l_lower++;
      if (l.x > 150 && l.x <= 300) l_upper++;
      if (l.x == 1000) l_single++;
      if (e.randomize() != 1) failed = 1;
      if (e.x == 20) e_single++;
      if (h.randomize() != 1) failed = 1;
      if (h.x < 0) h_negative++;
      if (h.x >= 5) h_positive++;
      if (h.x == 1) h_single++;
    end
    if (failed) $display("a call failed");
    check("shortint", s_lower, 1003, s_upper, 997, s_single);
    check("longint", l_lower, 1003, l_upper, 997, l_single);
    if (e_single == 4000) $display("empty: ok");
    else $display("empty: wrong");
    check("high $", h_negative, 1020, h_positive, 980, h_single);
  end
endmodule
