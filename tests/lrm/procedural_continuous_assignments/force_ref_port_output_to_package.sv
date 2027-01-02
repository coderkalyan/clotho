// A force through a ref port (23.3.3.2) holds the output port variable the port
// is connected to (10.6.2). The output port drives a package variable by an
// implied continuous assignment (23.3.3), which follows the forced value. A
// released variable with no continuous driver keeps the value until its next
// assignment.
package pk;
  int g;
endpackage

module forcer(ref int p);
  initial begin
    #1 force p = 99;
    #2 release p;
  end
endmodule

module child(output int o);
  forcer f(o);
  initial begin
    o = 1;
    #2 o = 2;
    #3 o = 3;
  end
endmodule

module top;
  child c(pk::g);
  initial begin
    #4 $display("%0d %0d", c.o, pk::g);
    #2 $display("%0d %0d", c.o, pk::g);
  end
endmodule
