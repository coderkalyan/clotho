// For an enum variable only the named constants among the values of default can be chosen, and
// they share its whole weight (18.5.3, 18.3).
module t;
  typedef enum {A = 0, B = 1, C = 4, D = 5} letter;

  class Item;
    rand letter e;
    constraint c { e dist {A := 1, default :/ 1}; }
  endclass

  Item h;
  int count[letter];
  bit ok;

  // By the Hoeffding bound a count of 4000 calls is this far from its expected value with
  // probability below 5e-9.
  function automatic bit near(int n, int expected);
    return n > expected - 200 && n < expected + 200;
  endfunction

  initial begin
    h = new;
    count[A] = 0;
    count[B] = 0;
    count[C] = 0;
    count[D] = 0;
    ok = 1;
    repeat (4000) begin
      if (h.randomize() != 1) ok = 0;
      if (h.e inside {A, B, C, D}) count[h.e]++;
      else ok = 0;
    end
    if (!near(count[A], 2000)) ok = 0;
    if (!near(count[B], 667) || !near(count[C], 667) || !near(count[D], 667)) ok = 0;
    if (ok) $display("weights: ok");
    else $display("weights: wrong");
  end
endmodule
