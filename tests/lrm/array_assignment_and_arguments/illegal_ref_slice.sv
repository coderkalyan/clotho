module top;
  int b [4];
  function automatic void poke(ref int a [2]);
    a[0] = 7;
  endfunction
  initial begin
    poke(b[1:2]);
  end
endmodule
