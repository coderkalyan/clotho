// 13.4.3: during a constant function call variables are initialized as in
// simulation: the bits of a 4-state variable not assigned are x.
module top;
  function logic [3:0] f();
    logic [3:0] n;
    n[0] = 1'b1;
    return n;
  endfunction

  localparam logic [3:0] P = f();

  initial $display("%b", P);
endmodule
