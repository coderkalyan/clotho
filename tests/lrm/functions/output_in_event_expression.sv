// 13.4: a function with an output argument shall not be called in an event
// expression.
module top;
  int v;

  function int f(output int o);
    o = 1;
    return 1;
  endfunction

  initial begin
    $display("start");
    @(f(v));
  end
endmodule
