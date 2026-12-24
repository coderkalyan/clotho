// 9.2.2.2.1 a): a variable declared within a called function is not in the list.
module top;
  int a, y;

  function int offset(int x);
    static int k;
    return x + k;
  endfunction

  always_comb y = offset(a);

  initial begin
    #1 offset.k = 5;
    #1 $display("k changed: y=%0d", y);
    a = 1;
    #1 $display("a changed: y=%0d", y);
  end
endmodule
