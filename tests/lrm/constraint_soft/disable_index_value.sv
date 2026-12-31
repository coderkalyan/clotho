// Whether a soft constraint refers to the element in disable soft depends on the element, not on how
// its index is written: a[k] is a[2] only in the calls in which k is 2 (18.5.13.2; ruling: question
// 3 of soft-details).
module t;
  class C;
    rand bit [1:0] a[3];
    int k;
    constraint c { soft a[k] == 1; disable soft a[2]; }
  endclass

  C c;
  bit failed, wrong_kept;
  bit [3:0] seen;

  function automatic void verdict(string what, bit ok);
    if (ok) $display("%s: ok", what);
    else $display("%s: wrong", what);
  endfunction

  initial begin
    c = new;
    repeat (500) begin
      c.k = 2;
      if (c.randomize() != 1) failed = 1;
      seen[c.a[2]] = 1;
      c.k = 1;
      if (c.randomize() != 1) failed = 1;
      if (c.a[1] != 1) wrong_kept = 1;
    end
    verdict("calls", !failed);
    verdict("same element", seen == 4'b1111);
    verdict("other element", !wrong_kept);
  end
endmodule
