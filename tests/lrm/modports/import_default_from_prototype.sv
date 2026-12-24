// 25.7: when the prototype and the declaration both give a default argument
// value, a call through the modport uses the one in the prototype.
interface bus;
  modport two (import function int pick(int x = 2));
  modport three (import function int pick(int x = 3));
  function int pick(int x = 1);
    return x;
  endfunction
endinterface

module user2 (bus.two p);
  initial #1 $display("modport two: %0d", p.pick());
endmodule

module user3 (bus.three p);
  initial #2 $display("modport three: %0d", p.pick());
endmodule

module top;
  bus b();
  user2 u2(.p(b));
  user3 u3(.p(b));
endmodule
