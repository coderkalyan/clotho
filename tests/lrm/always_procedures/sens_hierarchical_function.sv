// 9.2.2.2.1: a hierarchical function call is analyzed as a normal function; it
// reads the variables of the instance it names.
module sub;
  int v = 1;

  function int get();
    return v;
  endfunction
endmodule

module top;
  int y;

  sub u1();
  sub u2();

  always_comb y = u2.get();

  initial begin
    #1 u2.v = 5;
    #1 $display("u2.v changed: y=%0d", y);
  end
endmodule
