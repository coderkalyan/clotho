// A disable soft in a foreach has the priority of its iteration and place in the body. It discards the
// soft constraints of earlier iterations and those before it in its own, not those of later
// iterations (18.5.13.2, 18.5.13.1).
module t;
  class C;
    rand bit [1:0] x;
    bit m[3];
    constraint c {
      foreach (m[i]) {
        soft x != i;
        if (i == 1) disable soft x;
      }
    }
  endclass

  C c;
  bit failed;
  bit [3:0] seen;

  function automatic void verdict(string what, bit ok);
    if (ok) $display("%s: ok", what);
    else $display("%s: wrong", what);
  endfunction

  // x != 0 and x != 1 are discarded, x != 2 stays.
  initial begin
    c = new;
    repeat (500) begin
      if (c.randomize() != 1) failed = 1;
      seen[c.x] = 1;
    end
    verdict("calls", !failed);
    verdict("values", seen == 4'b1011);
  end
endmodule
