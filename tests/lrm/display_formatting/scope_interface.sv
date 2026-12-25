// In an interface %m prints the path of the interface instance, also when the
// function is called through a port.
interface bus_if #(parameter int T = 1);
  function void show();
    $display("%m");
  endfunction
  initial #T $display("%m");
endinterface

module user #(parameter int T = 1) (bus_if p);
  initial #T p.show();
endmodule

module top;
  bus_if #(1) b0 ();
  bus_if #(2) b1 ();
  user #(3) u0 (.p(b0));
  user #(4) u1 (.p(b1));
endmodule
