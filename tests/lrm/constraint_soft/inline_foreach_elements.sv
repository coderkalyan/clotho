// A foreach in the inline block overrides the soft constraints of the class element by element. An
// element that it leaves out keeps the one of the class (18.5.13, 18.5.13.1, 18.7).
module t;
  class C;
    rand bit [2:0] a[3];
    constraint c { foreach (a[i]) soft a[i] == 7; }
  endclass

  C c;
  bit failed, wrong_inline, wrong_class;

  function automatic void verdict(string what, bit ok);
    if (ok) $display("%s: ok", what);
    else $display("%s: wrong", what);
  endfunction

  initial begin
    c = new;
    repeat (20) begin
      if ((c.randomize() with { foreach (a[i]) if (i != 1) soft a[i] == i; }) != 1) failed = 1;
      if (c.a[0] != 0 || c.a[2] != 2) wrong_inline = 1;
      if (c.a[1] != 7) wrong_class = 1;
    end
    verdict("calls", !failed);
    verdict("inline", !wrong_inline);
    verdict("class", !wrong_class);
  end
endmodule
