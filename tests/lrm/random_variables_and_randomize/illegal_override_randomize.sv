class C;
  rand bit [3:0] x;
  function int randomize(); return 11; endfunction
endclass

module top;
  C p = new;
endmodule
