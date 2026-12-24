// 21.3.4.3, 7.4.5: $sscanf stores nothing when its argument is a nonexistent element of a
// fixed-size or dynamic array.
module top;
  int a [4] = '{10, 11, 12, 13};
  int d [];
  integer i;
  int code;

  function automatic void show(string label);
    $display("%s: %0d %0d %0d %0d, %0d: %0d %0d", label, a[0], a[1], a[2], a[3],
             d.size(), d[0], d[1]);
  endfunction

  initial begin
    d = '{20, 21};
    i = 7;
    code = $sscanf("42", "%d", a[i]);
    code = $sscanf("42", "%d", d[i]);
    show("high");
    i = -1;
    code = $sscanf("42", "%d", a[i]);
    code = $sscanf("42", "%d", d[i]);
    show("negative");
    i = 'x;
    code = $sscanf("42", "%d", a[i]);
    code = $sscanf("42", "%d", d[i]);
    show("unknown");
  end
endmodule
