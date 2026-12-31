// A single item can be a state variable or an element of an array of them. Its value is read in
// each call (18.5.3).
module t;
  class C;
    rand bit [3:0] x;
    bit [3:0] values[2] = '{1, 2};
    bit [3:0] v = 3;
    constraint c { x dist {values[0] := 1, v := 3}; }
  endclass

  C c;

  // By the Hoeffding bound a count of 4000 calls is this far from its expected value with
  // probability below 5e-9.
  function automatic bit near(int n, int expected);
    return n > expected - 200 && n < expected + 200;
  endfunction

  function automatic void check(string name, C h, int first, int second);
    int count[16];
    bit ok = 1;
    repeat (4000) begin
      if (h.randomize() != 1) ok = 0;
      count[h.x]++;
    end
    if (!near(count[first], 1000) || !near(count[second], 3000)) ok = 0;
    if (count[first] + count[second] != 4000) ok = 0;
    if (ok) $display("%s: ok", name);
    else $display("%s: wrong", name);
  endfunction

  initial begin
    c = new;
    check("1 and 3", c, 1, 3);
    c.values[0] = 9;
    c.v = 4;
    check("9 and 4", c, 9, 4);
  end
endmodule
