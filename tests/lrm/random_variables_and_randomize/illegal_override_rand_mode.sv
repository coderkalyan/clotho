class C;
  rand bit [3:0] x;
  function void rand_mode(bit on_off); endfunction
endclass

module top;
  C p = new;
endmodule
