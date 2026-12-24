// $sformat is a system task, and system task calls are ignored while a constant function
// is evaluated at elaboration. The same function formats when it is called at run time.
module sformat_constant_function;
  function automatic string tag(int n);
    string r;
    r = "unset";
    $sformat(r, "%0d", n);
    return r;
  endfunction

  localparam string T = tag(5);
  int v;

  initial begin
    v = 5;
    $display("elaboration: %s", T);
    $display("run time: %s", tag(v));
  end
endmodule
