// A soft constraint on an element past the end of a random array is discarded with a warning. It
// constrains none of the elements that exist (18.5.13; ruling of the request on missing elements).
module t;
  class C;
    rand bit [1:0] a[3];
    int k;
    constraint c { soft a[k] == 1; }
  endclass

  C c;
  bit failed;
  bit [3:0] seen[3];

  function automatic void verdict(string what, bit ok);
    if (ok) $display("%s: ok", what);
    else $display("%s: wrong", what);
  endfunction

  initial begin
    c = new;
    c.k = 3;
    repeat (500) begin
      if (c.randomize() != 1) failed = 1;
      foreach (seen[i]) seen[i][c.a[i]] = 1;
    end
    verdict("calls", !failed);
    verdict("elements", seen[0] == 4'b1111 && seen[1] == 4'b1111 && seen[2] == 4'b1111);
  end
endmodule
