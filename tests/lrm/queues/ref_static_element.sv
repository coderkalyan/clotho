// 13.5.2: a ref static argument shall not be passed an element of a dynamically
// sized array variable, such as a queue, even one with static lifetime.
module top;
  int q[$] = {1, 2};

  function automatic void set(ref static int r);
    r = 5;
  endfunction

  initial begin
    set(q[0]);
    $display("%0d", q[0]);
  end
endmodule
