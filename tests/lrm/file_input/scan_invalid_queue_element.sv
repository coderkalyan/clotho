// 21.3.4.3, 7.10.1: the write that $sscanf makes to a nonexistent queue element is ignored,
// with a warning.
module top;
  int q [$] = {30, 31};
  integer i;
  int code;

  function automatic void show(string label);
    $display("%s %0d: %0d %0d", label, q.size(), q[0], q[1]);
  endfunction

  initial begin
    i = 7;
    code = $sscanf("42", "%d", q[i]);
    show("high");
    i = -1;
    code = $sscanf("42", "%d", q[i]);
    show("negative");
    i = 'x;
    code = $sscanf("42", "%d", q[i]);
    show("unknown");
  end
endmodule
