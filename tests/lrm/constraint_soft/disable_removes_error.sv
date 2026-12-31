// A soft constraint that disable soft discards counts as the value 1, so a division by 0 in it is no
// error (18.5.13, 18.5.13.2; ruling: question 2 of soft-details).
module t;
  class C;
    rand bit [1:0] x;
    int n;
    constraint a { soft x == 10 / n; }
    constraint b { disable soft x; }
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
    c.n = 0;
    repeat (500) begin
      if (c.randomize() != 1) failed = 1;
      seen[c.x] = 1;
    end
    verdict("calls", !failed);
    verdict("values", seen == 4'b1111);
  end
endmodule
