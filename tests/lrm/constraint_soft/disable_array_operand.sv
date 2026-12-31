// A soft constraint that uses a whole array refers to each of its elements, so disable soft on one
// element discards it (18.5.13.2, 11.4.13; ruling: question 3 of soft-details).
module t;
  class C;
    rand bit [1:0] a[2];
    rand bit [1:0] y;
    constraint c { soft y inside {a}; disable soft a[1]; }
  endclass

  C c;
  bit failed, outside;

  function automatic void verdict(string what, bit ok);
    if (ok) $display("%s: ok", what);
    else $display("%s: wrong", what);
  endfunction

  // Without the soft constraint, y differs from both elements in 9 of 16 cases.
  initial begin
    c = new;
    repeat (500) begin
      if (c.randomize() != 1) failed = 1;
      if (c.y != c.a[0] && c.y != c.a[1]) outside = 1;
    end
    verdict("calls", !failed);
    verdict("y", outside);
  end
endmodule
