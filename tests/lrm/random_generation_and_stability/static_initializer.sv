// 18.14.1: static initializers draw from the initialization RNG of their module
// instance, interface instance or package, also through a function. Each such
// RNG starts from the default seed, so the only initializer of each gets the
// same number.
package pkg;
  int unsigned v = $urandom;
endpackage

interface ifc;
  int unsigned v = $urandom;
endinterface

module leaf;
  int unsigned v = $urandom;
endmodule

module by_function;
  function automatic int unsigned f();
    return $urandom;
  endfunction

  int unsigned v = f();
endmodule

module top;
  leaf        u1();
  leaf        u2();
  ifc         i1();
  by_function f1();
  by_function f2();

  initial begin
    $display("second module instance: %b", u1.v == u2.v);
    $display("interface instance: %b", u1.v == i1.v);
    $display("package: %b", u1.v == pkg::v);
    $display("through a function: %b", f1.v == f2.v);
  end
endmodule
