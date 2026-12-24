// 25.7: a default argument value that a call through the modport needs has to be
// in the prototype; one in the declaration alone does not serve.
interface bus;
  modport mp (import function int pick(int x));
  function int pick(int x = 1);
    return x;
  endfunction
endinterface

module user (bus.mp p);
  initial begin
    #1 $display("%0d", p.pick(4));
    $display("%0d", p.pick()); // illegal
  end
endmodule

module top;
  bus b();
  user u(.p(b));
endmodule
