// 25.2, 21.2.1.5: %m in a method names the interface instance, not the port or caller.
interface bus;
  function void show();
    $display("%m");
  endfunction
endinterface

module m(bus p);
  initial p.show();
endmodule

module top;
  bus i();
  m u(.p(i));
endmodule
