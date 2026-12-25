// A signed type is not equivalent to the unsigned type of the same size.
module top;
  int unsigned v;
  function automatic void set(ref int x);
    x = 1;
  endfunction
  initial begin
    set(v);
    $display("done");
  end
endmodule
