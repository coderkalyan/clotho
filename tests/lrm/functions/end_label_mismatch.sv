// 9.3.4: a name after endfunction shall be the name of the function.
module top;
  function int f();
    return 1;
  endfunction : g

  initial $display("done");
endmodule
