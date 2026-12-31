// An inline foreach with disable soft discards the soft constraints of the class on the elements
// that it selects. The condition can use a variable of the caller (18.5.13.2, 18.7).
module t;
  class C;
    rand bit [1:0] a[3];
    constraint c { foreach (a[i]) soft a[i] == 1; }
  endclass

  C c;
  int keep;
  bit failed, wrong_kept;
  bit [3:0] seen_0, seen_2;

  function automatic void verdict(string what, bit ok);
    if (ok) $display("%s: ok", what);
    else $display("%s: wrong", what);
  endfunction

  initial begin
    c = new;
    keep = 1;
    repeat (500) begin
      if ((c.randomize() with { foreach (a[i]) if (i != keep) disable soft a[i]; }) != 1) failed = 1;
      if (c.a[1] != 1) wrong_kept = 1;
      seen_0[c.a[0]] = 1;
      seen_2[c.a[2]] = 1;
    end
    verdict("calls", !failed);
    verdict("selected elements", seen_0 == 4'b1111 && seen_2 == 4'b1111);
    verdict("other element", !wrong_kept);
  end
endmodule
