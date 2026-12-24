// 11.4.1, 11.4.2, 13.5.2: through a ref argument the caller's variable changes at once.
module top;
  int g;
  function automatic void bump(ref int x);
    x += 3;
    $display("g=%0d", g);
    x++;
    $display("g=%0d", g);
  endfunction
  initial begin
    g = 1;
    bump(g);
  end
endmodule
