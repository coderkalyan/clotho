// A variable that appears only in the list of a soft dist or in the set of inside appears in the soft
// constraint, so disable soft on it discards both (18.5.13, 18.5.13.2; ruling: question 3 of
// soft-details).
module t;
  class C;
    rand bit [1:0] x, y, z;
    constraint c {
      soft y dist {x := 1, 3 := 1};
      soft z inside {x, 3};
      disable soft x;
    }
  endclass

  C c;
  bit failed, outside_dist, outside_inside;

  function automatic void verdict(string what, bit ok);
    if (ok) $display("%s: ok", what);
    else $display("%s: wrong", what);
  endfunction

  // Without the soft constraints, y is neither x nor 3 in 9 of 16 cases, and so is z.
  initial begin
    c = new;
    repeat (500) begin
      if (c.randomize() != 1) failed = 1;
      if (c.y != c.x && c.y != 3) outside_dist = 1;
      if (c.z != c.x && c.z != 3) outside_inside = 1;
    end
    verdict("calls", !failed);
    verdict("dist", outside_dist);
    verdict("inside", outside_inside);
  end
endmodule
