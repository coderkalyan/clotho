// In soft g -> x == 1 the whole implication is the soft constraint, so g appears in it and disable
// soft g discards it (18.5.13, 18.5.13.2).
module t;
  class C;
    rand bit g;
    rand bit [1:0] x;
    constraint c { soft g -> x == 1; disable soft g; }
  endclass

  C c;
  bit failed;
  bit [3:0] seen_0, seen_1;

  function automatic void verdict(string what, bit ok);
    if (ok) $display("%s: ok", what);
    else $display("%s: wrong", what);
  endfunction

  initial begin
    c = new;
    repeat (500) begin
      if (c.randomize() != 1) failed = 1;
      if (c.g) seen_1[c.x] = 1;
      else seen_0[c.x] = 1;
    end
    verdict("calls", !failed);
    verdict("g false", seen_0 == 4'b1111);
    verdict("g true", seen_1 == 4'b1111);
  end
endmodule
