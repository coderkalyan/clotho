// 6.21, 23.9: a static variable belongs to its own block, whatever another block of the function
// declares, and is initialized once.
package p;
  function int f(bit second);
    if (!second) begin
      static int n = 10;
      n++;
      return n;
    end
    else begin
      static int n = 20;
      n += 2;
      return n;
    end
  endfunction
endpackage

module top;
  initial
    repeat (2) $display("%0d %0d", p::f(0), p::f(1));
endmodule
