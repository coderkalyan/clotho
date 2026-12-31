// disable soft accepts a variable that is not declared rand. In a call that has the variable as an
// argument it is random, and its soft constraint is discarded (18.5.13.2, 18.11; ruling: question 2
// of disable-soft).
module t;
  class C;
    bit [1:0] v;
    constraint c { soft v == 1; disable soft v; }
  endclass

  C c;
  bit failed;
  bit [3:0] seen;

  function automatic void verdict(string what, bit ok);
    if (ok) $display("%s: ok", what);
    else $display("%s: wrong", what);
  endfunction

  initial begin
    c = new;
    repeat (500) begin
      if (c.randomize(v) != 1) failed = 1;
      seen[c.v] = 1;
    end
    verdict("calls", !failed);
    verdict("values", seen == 4'b1111);
  end
endmodule
