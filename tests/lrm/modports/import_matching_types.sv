// 25.7, 6.22.1: the argument types of a prototype have to match those of the
// declaration, which types written differently can do.
interface bus;
  modport mp (import function void put(bit signed [7:0] v, int w));
  function void put(byte v, bit signed [31:0] w);
    $display("v=%0d w=%0d", v, w);
  endfunction
endinterface

module user (bus.mp p);
  initial #1 p.put(-1, -70000);
endmodule

module top;
  bus b();
  user u(.p(b));
endmodule
