// A soft constraint of lower priority still selects a value from the set of a soft dist: only 5
// satisfies both (18.5.13.2, the example with block B3).
module t;
  class B;
    rand int x;
    constraint B1 { soft x == 5; }
    constraint B3 { soft x dist {5, 8}; }
  endclass

  B b;
  bit failed, other_seen;

  initial begin
    b = new;
    repeat (1000) begin
      if (b.randomize() != 1) failed = 1;
      if (b.x != 5) other_seen = 1;
    end
    if (failed) $display("a call failed");
    if (other_seen) $display("x is not always 5");
    else $display("x is always 5");
  end
endmodule
