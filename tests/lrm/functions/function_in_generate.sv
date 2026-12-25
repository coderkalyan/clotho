// 13.4.3, 27.3: a function may be declared in a generate block when it is not
// called as a constant function; each block has its own.
module top;
  for (genvar i = 0; i < 2; i++) begin : g
    function int f();
      return i + 5;
    endfunction
  end

  initial $display("%0d %0d", g[0].f(), g[1].f());
endmodule
