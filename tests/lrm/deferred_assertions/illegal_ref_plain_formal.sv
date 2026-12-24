// 16.4, 13.5.2: a plain ref formal may stand for an automatic variable; it cannot be a ref actual.
module top;
  int x = 5;
  function automatic void show(const ref int r);
    $display("r=%0d", r);
  endfunction
  function automatic void check(const ref int r);
    a1: assert #0 (0) else show(r);
  endfunction
  initial begin
    #1 check(x);
    x = 6;
    #1 $finish;
  end
endmodule
