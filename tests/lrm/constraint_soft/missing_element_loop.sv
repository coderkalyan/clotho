// In a foreach, only the iteration that reads past the end of the array loses its soft constraint,
// with a warning. The missing element is not read as 0 (18.5.13, 18.5.7.1; ruling of the request on
// missing elements).
module t;
  class C;
    rand bit [1:0] a[3];
    constraint c { foreach (a[i]) soft a[i] == a[i + 1]; }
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
      if (c.randomize() != 1) failed = 1;
      if (c.a[0] != c.a[1] || c.a[1] != c.a[2]) wrong_kept = 1;
      seen[c.a[2]] = 1;
    end
    verdict("calls", !failed);
    verdict("other iterations", !wrong_kept);
    verdict("last element", seen == 4'b1111);
  end
endmodule
