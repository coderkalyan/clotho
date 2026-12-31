// The expression can be an array element whose index is a state variable. The dist applies to the
// element selected in the call and to no other (18.5.3, 18.4).
module t;
  class C;
    rand bit [1:0] a[3];
    int i;
    constraint c { a[i] dist {0 := 1, 1 := 3}; }
  endclass

  C c;

  // By the Hoeffding bound a count of 4000 calls is this far from its expected value with
  // probability below 5e-9.
  function automatic bit near(int n, int expected);
    return n > expected - 200 && n < expected + 200;
  endfunction

  function automatic void check(C h, int index);
    int count[3][4];
    bit ok = 1;
    h.i = index;
    repeat (4000) begin
      if (h.randomize() != 1) ok = 0;
      foreach (count[e]) count[e][h.a[e]]++;
    end
    foreach (count[e, v])
      if (e != index) begin
        if (!near(count[e][v], 1000)) ok = 0;
      end
      else if (v > 1) begin
        if (count[e][v] != 0) ok = 0;
      end
      else if (!near(count[e][v], v == 0 ? 1000 : 3000)) ok = 0;
    if (ok) $display("element %0d: ok", index);
    else $display("element %0d: wrong", index);
  endfunction

  initial begin
    c = new;
    check(c, 0);
    check(c, 2);
  end
endmodule
