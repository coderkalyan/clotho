// disable soft under a random condition discards a soft dist where the condition is true. Elsewhere x
// stays in the set of the dist (18.5.13.2, 18.5.3; ruling: question 1 of soft-details and of
// disable-soft). How often each value occurs is not checked.
module t;
  class C;
    rand bit g;
    rand bit [1:0] x;
    constraint c { soft x dist {0 := 1, 1 := 9}; if (g) disable soft x; }
  endclass

  C c;
  bit failed;
  bit [3:0] seen_0, seen_1;

  function automatic void verdict(string what, bit ok);
    if (ok) $display("%s: ok", what);
    else $display("%s: wrong", what);
  endfunction

  // The least likely result is g at 0 with x at 0. With g at 0 in a third of the calls and x at 0 in a
  // tenth of those, 2000 calls miss it with probability below 1e-29.
  initial begin
    c = new;
    repeat (2000) begin
      if (c.randomize() != 1) failed = 1;
      if (c.g) seen_1[c.x] = 1;
      else seen_0[c.x] = 1;
    end
    verdict("calls", !failed);
    verdict("condition false", seen_0 == 4'b0011);
    verdict("condition true", seen_1 == 4'b1111);
  end
endmodule
