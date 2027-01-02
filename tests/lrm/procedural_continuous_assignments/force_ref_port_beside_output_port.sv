// A variable connected to an output port is a variable of its own, driven by an
// implied continuous assignment (6.5, 23.3.3). A force through a ref port
// (23.3.3.2) holds it and not the port's variable, and a release reestablishes
// the assignment (10.6.2).
module driver(output int o);
  initial begin
    o = 1;
    #2 o = 2;
  end
endmodule

module forcer(ref int p);
  initial begin
    #1 force p = 99;
    #3 release p;
  end
endmodule

module top;
  int v;
  driver d(v);
  forcer f(v);
  initial begin
    #3 $display("%0d %0d", v, d.o);
    #2 $display("%0d %0d", v, d.o);
  end
endmodule
