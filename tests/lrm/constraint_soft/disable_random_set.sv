// A set under a random condition replaces a default: disable soft discards the old value where the
// condition is true, and the soft constraint after it gives the new one (18.5.13.2; ruling: question
// 1 of soft-details).
module t;
  class C;
    rand bit g;
    rand bit [2:0] x;
    constraint c {
      soft x == 5;
      if (g) { disable soft x; soft x == 7; }
    }
  endclass

  C c;
  bit failed;
  bit [7:0] seen_0, seen_1;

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
    verdict("condition false", seen_0 == 8'b0010_0000);
    verdict("condition true", seen_1 == 8'b1000_0000);
  end
endmodule
