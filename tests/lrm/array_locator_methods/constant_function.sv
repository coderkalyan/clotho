// A constant function may use a locator on a local array, with the run-time result (13.4.3, 7.12.1).
module top;
  function automatic int last_below(int lim);
    int a[7:4] = '{10, 21, 32, 43};
    return a.find_last_index(x) with (x < lim)[0];
  endfunction

  localparam int FIXED = last_below(40);
  int lim = 40;
  initial begin
    $display("constant %0d", FIXED);
    $display("run time %0d", last_below(lim));
  end
endmodule
