// Every soft constraint of a later iteration has a higher priority than every one of an earlier
// iteration, also than one that stands further down in the body (18.5.13.1).
module t;
  class C;
    rand bit [3:0] x;
    bit m[2];
    constraint c {
      foreach (m[i]) {
        soft x == 10 + i;
        if (i == 0) soft x == 3;
      }
    }
  endclass

  C c;
  bit failed, wrong;

  function automatic void verdict(string what, bit ok);
    if (ok) $display("%s: ok", what);
    else $display("%s: wrong", what);
  endfunction

  // From low to high: 10, 3, 11.
  initial begin
    c = new;
    repeat (20) begin
      if (c.randomize() != 1) failed = 1;
      if (c.x != 11) wrong = 1;
    end
    verdict("calls", !failed);
    verdict("x", !wrong);
  end
endmodule
