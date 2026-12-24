// 13.5.2: a ref static argument can be passed a variable with static lifetime.
module top;
  int v = 1;

  function automatic void set(ref static int r);
    r = 5;
  endfunction

  initial begin
    set(v);
    $display("%0d", v);
  end
endmodule
