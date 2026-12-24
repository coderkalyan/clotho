// 25.7: with a full prototype, arguments can be bound by name.
interface bus;
  modport mp (import function int sub(int a, int b));
  function int sub(int a, int b);
    return a - b;
  endfunction
endinterface

module user (bus.mp p);
  initial #1 $display("%0d", p.sub(.b(3), .a(10)));
endmodule

module top;
  bus i();
  user u(.p(i));
endmodule
