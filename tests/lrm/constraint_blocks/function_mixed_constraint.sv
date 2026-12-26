// Only constraints whose variables all have the higher priority are solved with the argument.
// y < w also has w, so y is chosen without it, and the call fails if y is 8 (18.5.11).
module t;
  class C;
    rand bit [3:0] x, y;
    rand bit [2:0] w;
    function bit [3:0] same(bit [3:0] v);
      return v;
    endfunction
    constraint c {
      y inside {2, 4, 8};
      y < w;
      x <= same(y);
    }
  endclass

  C c;
  int failures;
  bit values_ok;

  // 1333 failures are expected. By the Hoeffding bound the probability of a count outside
  // 1133 to 1533 is below 5e-9.
  initial begin
    c = new;
    values_ok = 1;
    repeat (4000) begin
      if (c.randomize() != 1) failures++;
      else if (!(c.y inside {2, 4}) || c.y >= c.w || c.x > c.y) values_ok = 0;
    end
    $display("successful calls: %s", values_ok ? "ok" : "wrong");
    $display("share of failures: %s", failures >= 1133 && failures <= 1533 ? "ok" : "wrong");
  end
endmodule
