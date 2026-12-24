// 9.2.2.2.1: a function from a package is analyzed as a normal function.
package p;
  int v = 1;

  function int get();
    return v;
  endfunction
endpackage

module top;
  int y;

  always_comb y = p::get();

  initial begin
    #1 p::v = 5;
    #1 $display("p::v changed: y=%0d", y);
  end
endmodule
