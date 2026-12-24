// 16.4, 13.5.2: a ref static formal stands for a static variable, so it can be a ref actual.
module top;
  int x = 5;
  function automatic void show(const ref int r);
    $display("r=%0d", r);
  endfunction
  function automatic void check(const ref static int r);
    a1: assert #0 (0) else show(r);
  endfunction
  initial begin
    #1 check(x);
    x = 6;
    #1 $finish;
  end
endmodule
