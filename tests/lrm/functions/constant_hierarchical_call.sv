// 13.4.3: a constant function shall be local to the calling design element or in a
// package or $unit, not in another instance.
module sub;
  function int f(int a);
    return a;
  endfunction
endmodule

module top;
  sub u();

  localparam int P = u.f(3);

  initial $display("done");
endmodule
