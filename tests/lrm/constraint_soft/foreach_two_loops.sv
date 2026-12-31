// Iteration order ranks the constraints of one foreach. Of two foreach constraints the later one is
// higher as a whole, also if it has fewer iterations (18.5.13.1).
module t;
  class C;
    rand bit [3:0] x;
    bit four[4];
    bit two[2];
    constraint c {
      foreach (four[i]) soft x == i;
      foreach (two[i]) soft x == 8 + i;
    }
  endclass

  C c;
  bit failed, wrong;

  function automatic void verdict(string what, bit ok);
    if (ok) $display("%s: ok", what);
    else $display("%s: wrong", what);
  endfunction

  initial begin
    c = new;
    repeat (20) begin
      if (c.randomize() != 1) failed = 1;
      if (c.x != 9) wrong = 1;
    end
    verdict("calls", !failed);
    verdict("x", !wrong);
  end
endmodule
