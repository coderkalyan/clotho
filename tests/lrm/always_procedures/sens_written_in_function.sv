// 9.2.2.2.1 b): an expression written within a called function is not in the
// list, though the block itself only reads it.
module top;
  int a, tmp, y;

  function void store();
    tmp <= a;
  endfunction

  always_comb begin
    store();
    y = tmp;
  end

  initial begin
    #1 a = 5;
    #1 $display("tmp=%0d y=%0d", tmp, y);
    a = 6;
    #1 $display("tmp=%0d y=%0d", tmp, y);
  end
endmodule
