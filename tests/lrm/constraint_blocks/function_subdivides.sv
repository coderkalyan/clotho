// The argument is solved without a look at the constraints on the later variable, so the call
// fails if the chosen y leaves no x (18.5.11).
module t;
  class C;
    rand bit [3:0] x, y;
    function bit [3:0] same(bit [3:0] v);
      return v;
    endfunction
    constraint c {
      y inside {2, 4, 8};
      x == same(y);
      x < 4;
    }
  endclass

  C c;
  int failures;
  bit values_ok;

  // y is 4 or 8 in 2 of 3 calls: 2667 failures are expected. By the Hoeffding bound the
  // probability of a count outside 2467 to 2867 is below 5e-9.
  initial begin
    c = new;
    values_ok = 1;
    repeat (4000) begin
      if (c.randomize() != 1) failures++;
      else if (c.x != 2 || c.y != 2) values_ok = 0;
    end
    $display("successful calls: %s", values_ok ? "ok" : "wrong");
    $display("share of failures: %s", failures >= 2467 && failures <= 2867 ? "ok" : "wrong");
  end
endmodule
