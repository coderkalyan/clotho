// A range between enum constants contains all numbers between them, so [A:C] has the weight of 5
// values. Only the named ones can be chosen, and they share that weight (18.5.3, 18.3, 6.19.4).
module t;
  typedef enum {A = 0, B = 1, C = 4, D = 5} letter;

  class Item;
    rand letter e;
    constraint c { e dist {[A:C] := 1, D := 5}; }
  endclass

  Item h;
  int count[6];
  bit ok;

  // By the Hoeffding bound a count of 4000 calls is this far from its expected value with
  // probability below 5e-9.
  function automatic bit near(int n, int expected);
    return n > expected - 200 && n < expected + 200;
  endfunction

  // If the range had the weight of its 3 named values, D would be expected 2500 times.
  initial begin
    h = new;
    ok = 1;
    repeat (4000) begin
      if (h.randomize() != 1) ok = 0;
      count[h.e]++;
    end
    if (!near(count[0], 667) || !near(count[1], 667) || !near(count[4], 667)) ok = 0;
    if (!near(count[5], 2000)) ok = 0;
    if (count[2] != 0 || count[3] != 0) ok = 0;
    if (ok) $display("weights: ok");
    else $display("weights: wrong");
  end
endmodule
