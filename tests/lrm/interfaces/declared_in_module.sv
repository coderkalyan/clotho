// 25.3: an interface declared in a module is used there, before one of that name outside.
interface tag;
  localparam int V = 1;
endinterface

module a;
  interface tag;
    localparam int V = 2;
  endinterface
  tag i();
  initial #1 $display("a %0d", i.V);
endmodule

module b;
  tag i();
  initial #2 $display("b %0d", i.V);
endmodule

module top;
  a ua();
  b ub();
endmodule
