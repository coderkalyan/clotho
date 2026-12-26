// An argument of a function in a condition is solved first too, so y is uniform (18.5.11).
module t;
  class C;
    rand bit [1:0] x, y;
    function bit is_zero(bit [1:0] v);
      return v == 0;
    endfunction
    constraint c { if (is_zero(y)) x == 1; }
  endclass

  C c;
  int zeros;
  bit ok;

  // y is 0 in 1000 calls. By the Hoeffding bound the probability of a count outside 800 to 1200
  // is below 5e-9. If x and y were solved together, y would be 0 in 1 of 13 calls.
  initial begin
    c = new;
    ok = 1;
    repeat (4000) begin
      if (c.randomize() != 1) ok = 0;
      if (c.y == 0 && c.x != 1) ok = 0;
      zeros += (c.y == 0);
    end
    $display("values: %s", ok ? "ok" : "wrong");
    $display("uniform argument: %s", zeros >= 800 && zeros <= 1200 ? "ok" : "wrong");
  end
endmodule
