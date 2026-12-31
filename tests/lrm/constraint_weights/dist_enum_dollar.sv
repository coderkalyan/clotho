// For an enum expression $ is the limit of the base type and not the last named constant: [B:$] is
// 1 to 15 here and has the weight of 15 values (18.5.3, 11.4.13, 6.19.4).
module t;
  typedef enum bit [3:0] {A, B, C} letter;

  class Item;
    rand letter e;
    constraint c { e dist {[B:$] := 1, A := 1}; }
  endclass

  Item h;
  int count[16];
  bit ok;

  // By the Hoeffding bound a count of 4000 calls is this far from its expected value with
  // probability below 5e-9.
  function automatic bit near(int n, int expected);
    return n > expected - 200 && n < expected + 200;
  endfunction

  // If $ were C, A would be expected 1333 times.
  initial begin
    h = new;
    ok = 1;
    repeat (4000) begin
      if (h.randomize() != 1) ok = 0;
      count[h.e]++;
    end
    if (!near(count[0], 250) || !near(count[1], 1875) || !near(count[2], 1875)) ok = 0;
    if (count[0] + count[1] + count[2] != 4000) ok = 0;
    if (ok) $display("weights: ok");
    else $display("weights: wrong");
  end
endmodule
