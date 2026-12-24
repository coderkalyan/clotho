// 9.3.2: a return inside a fork block is illegal, as the function belongs to
// another process.
module top;
  function void f();
    fork return; join_none
  endfunction

  initial $display("done");
endmodule
