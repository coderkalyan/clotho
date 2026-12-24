// A $strobe in a function prints once for each call: from always_comb, and from inside an expression.
module top;
  int x, y, g;

  function void note();
    $strobe("%0d: y=%0d", $time, y);
  endfunction

  function automatic int f();
    $strobe("g=%0d", g);
    return 1;
  endfunction

  always_comb begin
    note();
    y = x + 1;
  end

  initial begin
    #10 x = 5;
    #10 x = 5;
    #10 x = 7;
    #10 g = 1;
    $display("f=%0d", f());
    g = 9;
    #10 $finish;
  end
endmodule
